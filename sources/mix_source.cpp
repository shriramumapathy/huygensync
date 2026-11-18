#include "mix_source.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "huysync/timeline/audio_format.hpp"

namespace huysync::sources {
namespace {

constexpr double kDetectorReleaseMs = 50.0;
constexpr double kRate = 48000.0;

double coef(double ms) { return std::exp(-1.0 / (std::max(ms, 0.01) * 1e-3 * kRate)); }

bool within(float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; }

}  // namespace

Status validate(const DuckSettings& d, std::size_t children) {
  if (!d.enabled) return ok_status();
  if (d.voice >= children) return Error{ErrorCode::kOutOfRange, "the voice must be one of the mixed sources"};
  if (children < 2) return Error{ErrorCode::kInvalidArgument, "ducking needs a voice and something to duck"};
  if (!within(d.threshold_db, -80.0F, 0.0F))
    return Error{ErrorCode::kOutOfRange, "threshold must be -80..0 dB"};
  if (!within(d.depth_db, -60.0F, 0.0F)) return Error{ErrorCode::kOutOfRange, "depth must be -60..0 dB"};
  if (!within(d.attack_ms, 1.0F, 1000.0F)) return Error{ErrorCode::kOutOfRange, "attack must be 1..1000 ms"};
  if (!within(d.release_ms, 10.0F, 5000.0F))
    return Error{ErrorCode::kOutOfRange, "release must be 10..5000 ms"};
  return ok_status();
}

MixControl::MixControl(const std::vector<float>& gains) : gains_(gains.size()) {
  for (std::size_t i = 0; i < gains.size(); ++i) gains_[i].store(gains[i], std::memory_order_relaxed);
}

void MixControl::set_gain(std::size_t child, float gain) noexcept {
  if (child < gains_.size() && std::isfinite(gain) && gain >= 0.0F)
    gains_[child].store(gain, std::memory_order_relaxed);
}

float MixControl::gain(std::size_t child) const noexcept {
  return child < gains_.size() ? gains_[child].load(std::memory_order_relaxed) : 0.0F;
}

Result<std::unique_ptr<MixSource>> MixSource::create(
    std::vector<std::unique_ptr<source::AudioSource>> children, std::shared_ptr<MixControl> control,
    DuckSettings duck) {
  if (children.empty() || children.size() > kMaxChildren)
    return Error{ErrorCode::kOutOfRange, "a mix has 1 to 8 sources"};
  if (!control || control->size() != children.size())
    return Error{ErrorCode::kInvalidArgument, "one gain per mixed source"};
  if (auto s = validate(duck, children.size()); !s) return s.error();
  std::unique_ptr<MixSource> m(new MixSource());
  m->info_.name = "mix of";
  m->info_.format = timeline::AudioFormat{kInternalRate, 2, timeline::SampleFormat::kF32};
  for (auto& src : children) {
    if (!src) return Error{ErrorCode::kInvalidArgument, "a mixed source is missing"};
    const auto& f = src->info().format;
    if (f.rate != kInternalRate)
      return Error{ErrorCode::kUnsupported,
                   "a mixed source must run at 48 kHz (" + src->info().name + " does not)"};
    if (auto v = timeline::validate(f); !v) return v.error();
    if (src->info().clock == source::SourceClock::kLive) m->info_.clock = source::SourceClock::kLive;
    m->info_.name += " " + src->info().name;
    Child c;
    c.bytes.resize((kBlockFrames + 1) * f.bytes_per_frame());
    c.samples.resize(kBlockFrames * f.channels);
    c.stereo.resize(kBlockFrames * 2);
    c.source = std::move(src);
    m->children_.push_back(std::move(c));
  }
  m->control_ = std::move(control);
  m->duck_ = duck;
  m->attack_coef_ = coef(duck.attack_ms);
  m->release_coef_ = coef(duck.release_ms);
  m->detector_release_ = coef(kDetectorReleaseMs);
  m->mix_.resize(kBlockFrames * 2);
  return m;
}

void MixSource::pull(Child& c, std::size_t frames, Duration timeout) noexcept {
  std::fill(c.stereo.begin(), c.stereo.begin() + static_cast<std::ptrdiff_t>(frames * 2), 0.0F);
  if (c.ended) return;
  const auto& f = c.source->info().format;
  const std::size_t bpf = f.bytes_per_frame();
  const std::size_t want = frames * bpf;
  // A pulled source is read until the block is full; a live one gives what it has (after one wait).
  for (int guard = 0; guard < 64 && c.held < want && !c.ended; ++guard) {
    auto r = c.source->read(std::span<std::byte>(c.bytes.data() + c.held, want - c.held),
                            guard == 0 ? timeout : Duration{0});
    if (!r) {
      c.ended = true;
      break;
    }
    c.held += r->bytes;
    if (r->end_of_stream) c.ended = true;
    if (r->bytes == 0) break;
  }
  const std::size_t got = std::min(c.held / bpf, frames);
  if (got == 0) return;
  timeline::to_float(std::span<const std::byte>(c.bytes.data(), got * bpf), f.sample,
                     std::span<float>(c.samples.data(), got * f.channels));
  timeline::to_stereo(std::span<const float>(c.samples.data(), got * f.channels), f.channels,
                      std::span<float>(c.stereo.data(), got * 2));
  // Keep what is left (a partial frame, or more than asked) for the next block.
  std::memmove(c.bytes.data(), c.bytes.data() + got * bpf, c.held - got * bpf);
  c.held -= got * bpf;
}

float MixSource::duck_step(float voice_peak) noexcept {
  const double peak = voice_peak;
  detector_ = peak > detector_ ? peak : detector_ * detector_release_;
  const double level_db = detector_ > 0.0 ? 20.0 * std::log10(detector_) : -120.0;
  const double want = level_db > duck_.threshold_db ? static_cast<double>(duck_.depth_db) : 0.0;
  const double c = want < reduction_db_ ? attack_coef_ : release_coef_;
  reduction_db_ = want + c * (reduction_db_ - want);
  return static_cast<float>(std::pow(10.0, reduction_db_ / 20.0));
}

Result<source::SourceRead> MixSource::read(std::span<std::byte> dst, Duration timeout) {
  const std::size_t frames = std::min(dst.size() / 8, kBlockFrames);
  source::SourceRead out;
  if (frames == 0) return out;
  // A live child may make the caller wait; the others are asked for what they have.
  bool waited = false;
  for (auto& c : children_) {
    const bool live = c.source->info().clock == source::SourceClock::kLive;
    pull(c, frames, live && !waited ? timeout : Duration{0});
    waited = waited || live;
  }
  float duck = 1.0F;
  for (std::size_t i = 0; i < frames; ++i) {
    if (duck_.enabled) {
      const auto& v = children_[duck_.voice].stereo;
      duck = duck_step(std::max(std::abs(v[2 * i]), std::abs(v[2 * i + 1])));
    }
    float l = 0.0F;
    float r = 0.0F;
    for (std::size_t k = 0; k < children_.size(); ++k) {
      const float g = control_->gain(k) * (duck_.enabled && k != duck_.voice ? duck : 1.0F);
      l += g * children_[k].stereo[2 * i];
      r += g * children_[k].stereo[2 * i + 1];
    }
    mix_[2 * i] = l;
    mix_[2 * i + 1] = r;
  }
  control_->publish_duck(duck);
  std::memcpy(dst.data(), mix_.data(), frames * 8);
  out.bytes = frames * 8;
  out.end_of_stream =
      std::all_of(children_.begin(), children_.end(), [](const Child& c) { return c.ended && c.held == 0; });
  return out;
}

void MixSource::interrupt() noexcept {
  for (auto& c : children_) c.source->interrupt();
}

}  // namespace huysync::sources
