#include "ingest_worker.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace huysync::engine::detail {

namespace {
constexpr std::size_t kMaxBytesPerFrame = timeline::kMaxChannels * 4;
}

IngestWorker::IngestWorker(timeline::TimelineRing& ring, const util::SeqLock<ScheduleState>& schedule,
                           util::Clock& clock, Duration lead, sync::IngestControllerConfig controller)
    : ring_(ring),
      schedule_(schedule),
      clock_(clock),
      lead_(lead),
      controller_([&] {
        controller.target_fill = lead;
        return controller;
      }()),
      waiter_(clock.make_waiter()),
      bytes_(kBlockFrames * kMaxBytesPerFrame + kMaxBytesPerFrame),
      samples_(kBlockFrames * timeline::kMaxChannels),
      stereo_(kBlockFrames * 2),
      out_(kBlockFrames * 2 * 4),
      voice_(kInternalRate.as_double(), kBlockFrames * 4) {}

Status IngestWorker::offer(std::unique_ptr<source::AudioSource> src) {
  if (src) {
    if (auto v = timeline::validate(src->info().format); !v) return v;
  }
  SourceSlot slot;
  if (src) {
    const auto& info = src->info();
    const double ratio = info.format.rate.as_double() / kInternalRate.as_double();
    // At exactly the internal rate a pulled source needs no conversion; cubic at a fixed zero phase is an
    // exact pass-through. Anything else gets the band-limited resampler.
    const bool passthrough = ratio == 1.0 && info.clock == source::SourceClock::kPulled;
    slot.resampler =
        dsp::make_resampler(passthrough ? dsp::ResamplerQuality::kFast : dsp::ResamplerQuality::kBalanced, 2,
                            ratio, kBlockFrames);
  }
  slot.source = std::move(src);
  if (!incoming_.try_push(std::move(slot))) return Error{ErrorCode::kBusy, "source change already pending"};
  waiter_->notify();
  return ok_status();
}

std::optional<SourceSlot> IngestWorker::take_retired() { return retired_.try_pop(); }

void IngestWorker::wake() noexcept {
  // current_ belongs to the ingest thread; a live read returns within its timeout, so no interrupt here.
  waiter_->notify();
}

void IngestWorker::reset_for_current() noexcept {
  eos_ = false;
  bytes_held_ = 0;
  controller_.reset();
  resync_live_ = true;
  if (current_.source) {
    live_ = current_.source->info().clock == source::SourceClock::kLive;
    nominal_ratio_ = current_.source->info().format.rate.as_double() / kInternalRate.as_double();
    current_.resampler->set_ratio(nominal_ratio_);
    current_.resampler->reset(static_cast<double>(current_.resampler->lookahead()) - 1.0);
  }
}

void IngestWorker::swap_to_pending() noexcept {
  const bool had = current_.source != nullptr;
  if (had && !retired_.try_push(std::move(current_))) return;  // keep it rather than free it here
  current_ = std::move(pending_);
  pending_ = SourceSlot{};
  fade_out_left_ = 0;
  fade_in_left_ = had && current_.source ? kFadeFrames : 0;
  written_ = 0;
  reset_for_current();
}

void IngestWorker::adopt() noexcept {
  while (auto slot = incoming_.try_pop()) {
    if (pending_.source && !retired_.try_push(std::move(pending_))) continue;  // superseded before it played
    pending_ = std::move(*slot);
    if (!current_.source || eos_) {
      swap_to_pending();
    } else if (fade_out_left_ == 0) {
      fade_out_left_ = kFadeFrames;
      fade_started_ = clock_.now();
    }
  }
}

std::size_t IngestWorker::apply_fades(std::size_t frames) noexcept {
  for (std::size_t i = 0; i < frames; ++i) {
    float g = 1.0F;
    if (fade_out_left_ > 0) {
      g = static_cast<float>(--fade_out_left_) / static_cast<float>(kFadeFrames);
      if (fade_out_left_ == 0) {
        // The old source has faded to silence: stop here; the switch happens at the end of this tick.
        out_[2 * i] *= g;
        out_[2 * i + 1] *= g;
        return i + 1;
      }
    } else if (fade_in_left_ > 0) {
      g = 1.0F - static_cast<float>(--fade_in_left_) / static_cast<float>(kFadeFrames);
    } else if (pending_.source) {
      return i;  // faded out completely: nothing more from the old source
    }
    out_[2 * i] *= g;
    out_[2 * i + 1] *= g;
  }
  return frames;
}

std::size_t IngestWorker::pump(std::size_t max_frames, Duration timeout) noexcept {
  const auto& fmt = current_.source->info().format;
  const std::size_t bpf = fmt.bytes_per_frame();
  const std::size_t want_bytes = std::min(max_frames, kBlockFrames) * bpf;
  if (want_bytes <= bytes_held_) return 0;
  auto r = current_.source->read(std::span<std::byte>(bytes_.data() + bytes_held_, want_bytes - bytes_held_),
                                 timeout);
  if (!r) {
    eos_ = true;
    return 0;
  }
  if (r->end_of_stream) eos_ = true;
  bytes_held_ += r->bytes;
  const std::size_t frames = bytes_held_ / bpf;
  if (frames == 0) return 0;
  const std::size_t used = frames * bpf;
  timeline::to_float(std::span<const std::byte>(bytes_.data(), used), fmt.sample,
                     std::span<float>(samples_.data(), frames * fmt.channels));
  timeline::to_stereo(std::span<const float>(samples_.data(), frames * fmt.channels), fmt.channels,
                      std::span<float>(stereo_.data(), frames * 2));
  // Keep the partial frame for the next read: frame alignment survives any byte count.
  std::memmove(bytes_.data(), bytes_.data() + used, bytes_held_ - used);
  bytes_held_ -= used;

  std::span<const float> in{stereo_.data(), frames * 2};
  while (!in.empty()) {
    const auto res = current_.resampler->process(in, out_);
    const std::size_t keep = apply_fades(res.produced);
    normalizer_.process(std::span<float>(out_.data(), keep * 2));
    voice_.process(std::span<float>(out_.data(), keep * 2));
    if (keep > 0) {
      ring_.write(std::span<const float>(out_.data(), keep * 2));
      written_ += static_cast<std::int64_t>(keep);
    }
    in = in.subspan(res.consumed * 2);
    if (res.consumed == 0 && res.produced == 0) break;
  }
  return frames;
}

void IngestWorker::tick(Duration read_timeout) {
  adopt();
  if (const auto l = loudness_.load(); !(l == normalizer_.settings())) normalizer_.set(l);
  if (const auto v = voice_settings_.load(); !(v == voice_.settings())) voice_.set(v);
  const ScheduleState sched = schedule_.load();
  const TimePoint now = clock_.now();
  const Duration dt = last_tick_ == TimePoint{} ? Duration{0} : now - last_tick_;
  last_tick_ = now;
  IngestStatus st;
  if (!sched.started || !current_.source) {
    status_.store(st);
    return;
  }
  const double ingest_pos = to_schedule(sched).ingest_position(now);
  const double lead_frames = to_seconds(lead_) * kInternalRate.as_double();
  st.active = !eos_;

  if (!eos_) {
    if (!live_) {
      // Never let the ring fall behind the schedule (late start, slow decoder): skip ahead with silence.
      if (static_cast<double>(ring_.write_position().value()) < ingest_pos) {
        ring_.skip_to(TimelinePos{static_cast<std::int64_t>(std::ceil(ingest_pos))});
        current_.resampler->reset(static_cast<double>(current_.resampler->lookahead()) - 1.0);
      }
      for (int guard = 0; guard < 64 && !eos_; ++guard) {
        const double missing = ingest_pos + lead_frames - static_cast<double>(ring_.write_position().value());
        if (missing <= 0.0) break;
        const auto out_frames = static_cast<std::size_t>(std::ceil(missing));
        const std::size_t in_frames =
            std::max<std::size_t>(current_.resampler->input_needed(std::min(out_frames, kBlockFrames)), 1);
        if (pump(in_frames, Duration{0}) == 0 && bytes_held_ == 0) break;
      }
    } else {
      if (resync_live_ || static_cast<double>(ring_.write_position().value()) < ingest_pos) {
        // Just started, or starved: continue `lead` ahead of the schedule rather than forever late.
        ring_.skip_to(TimelinePos{static_cast<std::int64_t>(std::ceil(ingest_pos + lead_frames))});
        controller_.reset();
        resync_live_ = false;
      }
      pump(kBlockFrames, read_timeout);
      for (int guard = 0; guard < 16 && pump(kBlockFrames, Duration{0}) > 0; ++guard) {
      }
      const double fill = static_cast<double>(ring_.write_position().value()) - ingest_pos;
      const double trim = controller_.update(from_seconds(fill / kInternalRate.as_double()), dt);
      current_.resampler->set_ratio(nominal_ratio_ * (1.0 + trim));
    }
  }
  // Complete a switch once the old source has faded out, ended, or (live) stopped delivering.
  if (pending_.source && (fade_out_left_ == 0 || eos_ || now - fade_started_ > kMaxFadeWait))
    swap_to_pending();
  st.end_of_stream = eos_;
  if (current_.source && written_ > 0 && !pending_.source) {
    st.anchored = true;
    st.anchor = static_cast<double>(ring_.write_position().value() - written_);
  }
  st.fill_ms = (static_cast<double>(ring_.write_position().value()) - ingest_pos) / 48.0;
  st.trim = controller_.trim();
  st.loudness_lufs = normalizer_.estimate_lufs();
  st.loudness_gain_db = normalizer_.settings().enabled ? normalizer_.gain_db() : 0.0;
  status_.store(st);
}

void IngestWorker::run(const std::stop_token& stop, Duration period) {
  const std::stop_callback on_stop(stop, [this] { wake(); });
  while (!stop.stop_requested()) {
    tick(period);
    if (!current_.source || !live_ || eos_) waiter_->wait_until(clock_.now() + period);
  }
}

}  // namespace huysync::engine::detail
