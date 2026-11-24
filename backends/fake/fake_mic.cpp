#include "fake/fake_mic.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace huysync::backends::fake {
namespace {

// A filter whose coefficient crossfade is over before the first sample is recorded.
dsp::BiquadEq settled(double rate, const dsp::EqSettings& eq) {
  dsp::BiquadEq f(rate);
  f.set(eq);
  std::vector<float> settle(2 * 4096, 0.0F);
  f.process(settle);
  return f;
}

}  // namespace

FakeMic::FakeMic(FakeMicConfig config, util::Clock& clock)
    : config_(std::move(config)),
      clock_(clock),
      rng_(config_.seed),
      noise_(0.0, config_.noise_rms > 0 ? config_.noise_rms : 1e-12),
      lowpass_(config_.rate) {
  if (config_.info.id.empty()) config_.info.id = DeviceId{"fake-mic"};
  if (config_.lowpass_hz > 0.0) {
    dsp::EqSettings eq;
    eq.bands[0] =
        dsp::EqBand{true, dsp::BandType::kLowPass, static_cast<float>(config_.lowpass_hz), 0.707F, 0.0F};
    lowpass_ = settled(config_.rate, eq);
  }
  for (const auto& s : config_.sources) colours_.push_back(settled(config_.rate, s.colour));
}

void FakeMic::add_source(RoomSource s) {
  colours_.push_back(settled(config_.rate, s.colour));
  config_.sources.push_back(std::move(s));
}

Result<device::StreamFormat> FakeMic::open(const device::StreamRequest&) {
  open_ = true;
  start_ = clock_.now();
  produced_ = 0;
  device::StreamFormat f;
  f.rate = SampleRate{static_cast<std::uint32_t>(config_.rate)};
  f.channels = 1;
  f.sample = timeline::SampleFormat::kF32;
  f.buffer_size = Frames{static_cast<std::int64_t>(config_.rate)};
  f.period_size = Frames{static_cast<std::int64_t>(config_.rate / 100)};
  return f;
}

void FakeMic::close() { open_ = false; }

TimePoint FakeMic::recordable_until() const {
  TimePoint until = clock_.now();
  if (!config_.wait_for_outputs) return until;
  // heard() looks half a millisecond past the instant it returns; keep a whole one in hand.
  constexpr Duration kMargin = std::chrono::milliseconds(1);
  for (const auto& s : config_.sources) {
    const TimePoint settled = s.output->settled_until();
    if (settled == TimePoint::max() || s.paths.empty()) continue;
    Duration shortest = s.paths.front().delay;
    for (const auto& p : s.paths) shortest = std::min(shortest, p.delay);
    until = std::min(until, settled + propagation(s.distance_m) + shortest - kMargin);
  }
  return until;
}

Result<device::CaptureChunk> FakeMic::read(std::span<float> out, Duration) {
  if (!open_) return Error{ErrorCode::kUnavailable, "microphone not open"};
  const double true_rate = config_.rate * (1.0 + config_.clock_ppm * 1e-6);
  const double now_s = to_seconds(recordable_until() - start_);
  const auto available = static_cast<std::int64_t>(std::floor(now_s * true_rate)) - produced_;
  const auto n =
      static_cast<std::size_t>(std::clamp<std::int64_t>(available, 0, static_cast<std::int64_t>(out.size())));
  device::CaptureChunk chunk;
  chunk.frames = n;
  chunk.first_frame_time = start_ + from_seconds(static_cast<double>(produced_) / config_.rate);
  const double jitter = to_seconds(config_.stamp_jitter);
  chunk.measured_time = start_ + from_seconds(static_cast<double>(produced_) / true_rate +
                                              (jitter > 0.0 ? (2.0 * jitter_(rng_) - 1.0) * jitter : 0.0));
  std::vector<float> stereo(2);
  for (std::size_t i = 0; i < n; ++i) {
    const TimePoint t =
        start_ + from_seconds(static_cast<double>(produced_ + static_cast<std::int64_t>(i)) / true_rate);
    double acc = 0.0;
    for (std::size_t k = 0; k < config_.sources.size(); ++k) {
      const auto& src = config_.sources[k];
      const Duration base = propagation(src.distance_m);
      double heard = 0.0;
      for (const auto& p : src.paths) {
        const TimePoint at = t - base - p.delay;
        if (const auto s = config_.band_limited ? src.output->heard(at) : src.output->sounding(at))
          heard += p.gain * 0.5 * ((*s)[0] + (*s)[1]);
      }
      std::array<float, 2> one{static_cast<float>(heard), static_cast<float>(heard)};
      colours_[k].process(one);
      acc += one[0];
    }
    if (config_.noise_rms > 0) acc += noise_(rng_);
    stereo[0] = stereo[1] = static_cast<float>(acc * config_.input_gain);
    if (config_.lowpass_hz > 0.0) lowpass_.process(stereo);
    out[i] = std::clamp(stereo[0], -1.0F, 1.0F);
  }
  produced_ += static_cast<std::int64_t>(n);
  return chunk;
}

}  // namespace huysync::backends::fake
