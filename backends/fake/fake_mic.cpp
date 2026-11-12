#include "fake/fake_mic.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::backends::fake {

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
    lowpass_.set(eq);
    std::vector<float> settle(2 * 2048, 0.0F);
    lowpass_.process(settle);  // let the coefficient crossfade finish before recording
  }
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

Result<device::CaptureChunk> FakeMic::read(std::span<float> out, Duration) {
  if (!open_) return Error{ErrorCode::kUnavailable, "microphone not open"};
  const double now_s = to_seconds(clock_.now() - start_);
  const auto available = static_cast<std::int64_t>(std::floor(now_s * config_.rate)) - produced_;
  const auto n =
      static_cast<std::size_t>(std::clamp<std::int64_t>(available, 0, static_cast<std::int64_t>(out.size())));
  device::CaptureChunk chunk;
  chunk.frames = n;
  chunk.first_frame_time = start_ + from_seconds(static_cast<double>(produced_) / config_.rate);
  std::vector<float> stereo(2);
  for (std::size_t i = 0; i < n; ++i) {
    const TimePoint t =
        start_ + from_seconds(static_cast<double>(produced_ + static_cast<std::int64_t>(i)) / config_.rate);
    double acc = 0.0;
    for (const auto& src : config_.sources) {
      const Duration base = propagation(src.distance_m);
      for (const auto& p : src.paths) {
        if (const auto s = src.output->sounding(t - base - p.delay))
          acc += p.gain * 0.5 * ((*s)[0] + (*s)[1]);
      }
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
