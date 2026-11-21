#include "output_worker.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::engine::detail {

OutputWorker::OutputWorker(device::OutputDevice& device, std::shared_ptr<OutputChannel> channel,
                           const timeline::TimelineRing& ring, const util::SeqLock<ScheduleState>& schedule,
                           util::Clock& clock, const WorkerConfig& config)
    : device_(device),
      channel_(std::move(channel)),
      schedule_(schedule),
      clock_(clock),
      config_(config),
      waiter_(clock.make_waiter()),
      fetcher_(ring, duration_to_frames(config.crossfade, kInternalRate).count()) {}

Status OutputWorker::open() {
  channel_->state.store(OutputState::kOpening, std::memory_order_release);
  device::StreamRequest req;
  const auto& rates = device_.info().rates;
  req.rate = rates.empty() ? kInternalRate : SampleRate{rates.front()};
  req.buffer_target = config_.buffer_target;
  req.period = config_.period;
  auto fmt = device_.open(req);
  if (!fmt) return fmt.error();
  if (fmt->channels != 2 || fmt->rate.hz() < timeline::kMinRate || fmt->rate.hz() > timeline::kMaxRate) {
    device_.close();
    return Error{ErrorCode::kUnsupported, "device negotiated an unsupported format"};
  }
  const bool rebuild = !chain_ || fmt->rate != format_.rate || fmt->sample != format_.sample;
  format_ = *fmt;
  if (rebuild) {
    dsp::ChainConfig cc;
    cc.device_rate = format_.rate.as_double();
    cc.quality = config_.quality;
    cc.device_bits = timeline::bit_depth(format_.sample);
    cc.fade_in_ms = to_ms(config_.fade_in);
    cc.max_block_frames = static_cast<std::size_t>(std::max<std::int64_t>(format_.buffer_size.count(), 1));
    chain_ = std::make_unique<dsp::OutputChain>(cc);
    out_.assign(cc.max_block_frames * 2, 0.0F);
    dll_ = std::make_unique<sync::DelayLockedLoop>(format_.rate, config_.dll);
  } else {
    dll_->reset();
  }
  target_frames_ =
      std::min(duration_to_frames(config_.buffer_target, format_.rate).count(), format_.buffer_size.count());
  channel_->device_rate.store(format_.rate.hz(), std::memory_order_relaxed);
  chain_->set_params(channel_->params.current());
  fixed_avg_ = -1.0;
  needs_position_ = true;
  playing_ = false;
  xruns_ = 0;
  last_progress_ = clock_.now();
  channel_->timing.store(sync::OutputTiming{});
  channel_->state.store(OutputState::kPriming, std::memory_order_release);
  return ok_status();
}

void OutputWorker::resume() {
  phase_.store(kResumed, std::memory_order_release);
  waiter_->notify();
}

void OutputWorker::wake() noexcept {
  device_.interrupt();
  waiter_->notify();
}

void OutputWorker::go_lost() noexcept {
  channel_->state.store(OutputState::kLost, std::memory_order_release);
  sync::OutputTiming t;
  t.valid = false;
  channel_->timing.store(t);
  phase_.store(kParked, std::memory_order_release);
}

void OutputWorker::reset_position(double timeline_pos) noexcept {
  const double fl = std::floor(timeline_pos);
  const auto look = static_cast<std::int64_t>(chain_->lookahead());
  base_ = static_cast<std::int64_t>(fl) - look;
  chain_->reset(static_cast<double>(look) + (timeline_pos - fl));
  fetcher_.start_at(base_);
  seek_pending_ = false;
}

double OutputWorker::next_timeline_position() noexcept {
  const double p = chain_->position();
  if (seek_pending_ && p >= static_cast<double>(seek_index_)) {
    base_ += seek_delta_;
    seek_pending_ = false;
  }
  return static_cast<double>(base_) + p;
}

void OutputWorker::apply_seek(double frames) noexcept {
  const auto delta = static_cast<std::int64_t>(std::llround(frames));
  if (std::abs(delta) > config_.ring_capacity.count() / 4) {
    reset_position(next_timeline_position() + frames);
    return;
  }
  if (seek_pending_) {  // fold an unfinished mapping change first
    base_ += seek_delta_;
    seek_pending_ = false;
  }
  seek_index_ = chain_->frames_fetched();
  seek_delta_ = delta;
  seek_pending_ = true;
  fetcher_.seek(delta);
}

void OutputWorker::publish(const device::TimingSnapshot& snap, std::int64_t written,
                           std::int64_t queued) noexcept {
  sync::OutputTiming t;
  t.valid = true;
  t.locked = dll_->locked();
  t.ref_frame = dll_->reference_frame();
  t.ref_time_ns = dll_->reference_time().time_since_epoch().count();
  t.seconds_per_frame = dll_->seconds_per_frame();
  t.frames_written = written;
  t.next_position = next_timeline_position();
  t.queued = queued;
  t.xruns = snap.xruns;
  t.seek_ack = seek_ack_;
  t.probe_done = probe_done_;
  t.measured_at_ns = snap.timestamp.time_since_epoch().count();
  channel_->timing.store(t);
  const double fixed_s =
      static_cast<double>(std::max<std::int64_t>(snap.frames_fixed, 0)) / format_.rate.as_double();
  channel_->fixed_delay_ns.store(from_seconds(fixed_s).count(), std::memory_order_relaxed);
}

void OutputWorker::mix_probe(std::span<float> block, double p0, double ratio) noexcept {
  if (probe_.seq == 0 || probe_.seq == probe_done_ || probe_.samples == nullptr) return;
  const std::size_t frames = block.size() / 2;
  const auto len = static_cast<double>(probe_.length);
  const auto at = [&](std::int64_t i) {
    return i < 0 || i >= static_cast<std::int64_t>(probe_.length) ? 0.0
                                                                  : static_cast<double>(probe_.samples[i]);
  };
  for (std::size_t j = 0; j < frames; ++j) {
    const double k = p0 + static_cast<double>(j) * ratio - probe_.start_position;
    if (k < 0.0 || k >= len - 1.0) continue;
    // Six-point Lagrange between the probe's samples: a straight line would dull its top octave (2 dB at
    // 10 kHz half-way between samples), and room correction would then boost what is not missing.
    const auto i = static_cast<std::int64_t>(k);
    const double f = k - static_cast<double>(i);
    double v = 0.0;
    for (int a = -2; a <= 3; ++a) {
      double w = 1.0;
      for (int b = -2; b <= 3; ++b) {
        if (b != a) w *= (f - b) / static_cast<double>(a - b);
      }
      v += w * at(i + a);
    }
    const auto out = static_cast<float>(probe_.gain * v);
    if ((probe_.channels & 1U) != 0) block[2 * j] += out;
    if ((probe_.channels & 2U) != 0) block[2 * j + 1] += out;
  }
  if (p0 + static_cast<double>(frames) * ratio - probe_.start_position >= len) probe_done_ = probe_.seq;
}

bool OutputWorker::step(Duration wait_timeout) {
  int ph = phase_.load(std::memory_order_acquire);
  if (ph == kParked) return false;
  if (ph == kResumed) {
    phase_.store(kRunning, std::memory_order_relaxed);
    last_progress_ = clock_.now();
  }
  const device::WaitResult w = device_.wait_writable(wait_timeout);
  const TimePoint now = clock_.now();
  if (w == device::WaitResult::kInterrupted) return true;
  if (w == device::WaitResult::kError) {
    go_lost();
    return false;
  }
  if (w == device::WaitResult::kTimeout) {
    if (now - last_progress_ >= config_.lost_timeout) {
      go_lost();
      return false;
    }
    return true;
  }
  last_progress_ = now;

  device::TimingSnapshot snap = device_.timing();
  if (!snap.valid) return true;
  smooth_fixed_delay(snap);
  if (snap.xruns != xruns_) {
    xruns_ = snap.xruns;
    dll_->reset();
  }
  dll_->update(snap.frames_written - snap.frames_queued, snap.timestamp);

  const ScheduleState sched = schedule_.load();
  if (needs_position_) {
    if (!sched.started) return true;
    // Start where the schedule says the next written frame should be: no resync needed at start.
    const double rate = format_.rate.as_double();
    const TimePoint sound = snap.timestamp + from_seconds(static_cast<double>(snap.frames_queued) / rate) +
                            Duration{channel_->latency_ns.load(std::memory_order_relaxed)};
    reset_position(to_schedule(sched).sounding_position(sound));
    needs_position_ = false;
  }

  // Parameters: muted unless the sync thread says this output is in time.
  const OutputState state = channel_->state.load(std::memory_order_acquire);
  const bool playing = state == OutputState::kLocked || state == OutputState::kDegraded;
  if (channel_->params.fetch() || playing != playing_) {
    dsp::ChainParams p = channel_->params.current();
    p.muted = p.muted || !playing;
    chain_->set_params(p);
    if (playing && !playing_) chain_->fade_in();  // joined, or back after a drop-out
    playing_ = playing;
  }
  channel_->command.fetch();
  const SyncCommand& cmd = channel_->command.current();
  const double ratio = dll_->seconds_per_frame() * kInternalRate.as_double() * (1.0 + cmd.trim);
  const std::int64_t want = frames_wanted(snap);
  // A seek addressed to a position is made inside the block that reaches it, after `split` frames.
  std::int64_t split = -1;
  if (cmd.seek_seq > seek_ack_) {
    const double p = next_timeline_position();
    if (cmd.seek_at < 0.0 || p >= cmd.seek_at) {
      apply_seek(cmd.seek_frames);
      seek_ack_ = cmd.seek_seq;
    } else if (want > 0 && p + static_cast<double>(want) * ratio > cmd.seek_at) {
      split = std::clamp<std::int64_t>(static_cast<std::int64_t>((cmd.seek_at - p) / ratio), 0, want);
    }
  }
  chain_->set_ratio(ratio);
  if (channel_->probe.fetch()) probe_ = channel_->probe.current();

  std::int64_t accepted = 0;
  if (want > 0) {
    std::span<float> block{out_.data(), static_cast<std::size_t>(want) * 2};
    const double p0 = next_timeline_position();
    if (split >= 0) {
      const auto at = static_cast<std::size_t>(split) * 2;
      chain_->render(block.first(at), fetcher_);
      apply_seek(cmd.seek_frames);
      seek_ack_ = cmd.seek_seq;
      chain_->render(block.subspan(at), fetcher_);
    } else {
      chain_->render(block, fetcher_);
    }
    channel_->meter.store(chain_->meter().reading());
    chain_->meter().scope(scope_);
    channel_->scope.store(scope_);
    mix_probe(block, p0, ratio);
    const auto r = device_.write(block);
    if (!r) {
      go_lost();
      return false;
    }
    accepted = static_cast<std::int64_t>(r.value());
  }
  publish(snap, snap.frames_written + accepted, snap.frames_queued + accepted);
  return true;
}

// A device reports the delay behind its buffer (codec, transport) coarsely: a Bluetooth PCM's value jumps
// by milliseconds from one wake to the next while the sound does not. Taken as it comes, that noise reads
// as sync error and causes resyncs. The buffer fill is exact, so only the fixed part is averaged; a change
// larger than any noise (the stream starting, a codec switch) is followed at once. HUYSYNC_RT
void OutputWorker::smooth_fixed_delay(device::TimingSnapshot& snap) noexcept {
  const std::int64_t fixed = std::clamp<std::int64_t>(snap.frames_fixed, 0, snap.frames_queued);
  const std::int64_t fillable = snap.frames_queued - fixed;
  const auto raw = static_cast<double>(fixed);
  const double step = to_seconds(kFixedStep) * format_.rate.as_double();
  const bool jump = fixed_avg_ < 0.0 || std::abs(raw - fixed_avg_) > step;
  fixed_avg_ = jump ? raw : fixed_avg_ + kFixedSmoothing * (raw - fixed_avg_);
  snap.frames_fixed = static_cast<std::int64_t>(std::llround(fixed_avg_));
  snap.frames_queued = fillable + snap.frames_fixed;
}

// How many frames bring the fillable part of the queue up to the target. HUYSYNC_RT
std::int64_t OutputWorker::frames_wanted(const device::TimingSnapshot& snap) const noexcept {
  const std::int64_t fillable =
      snap.frames_queued - std::clamp<std::int64_t>(snap.frames_fixed, 0, snap.frames_queued);
  return std::clamp<std::int64_t>(target_frames_ - fillable, 0, static_cast<std::int64_t>(out_.size() / 2));
}

void OutputWorker::run(const std::stop_token& stop) {
  const std::stop_callback on_stop(stop, [this] { wake(); });
  while (!stop.stop_requested()) {
    if (!step(config_.lost_timeout)) {
      while (!stop.stop_requested() && phase_.load(std::memory_order_acquire) == kParked) {
        waiter_->wait_until(clock_.now() + std::chrono::seconds(1));
      }
    }
  }
}

}  // namespace huysync::engine::detail
