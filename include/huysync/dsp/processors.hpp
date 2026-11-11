// Per-output processing stages that run at the timeline rate, before the resampler: routing, gain with a
// ramp, and a soft limiter; plus TPDF dither after the resampler.
// Contract: every parameter change is click-free: gain ramps over 20 ms, routing changes crossfade.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe: no allocation after
// construction, no locks, no I/O.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace huysync::dsp {

enum class RouteMode : std::uint8_t { kStereo, kLeft, kRight, kMono };

std::string_view to_string(RouteMode m) noexcept;
std::optional<RouteMode> route_mode_from_string(std::string_view s) noexcept;

// Stereo in, stereo out. kLeft/kRight play one channel on both outputs (one half of a stereo pair);
// kMono plays (L+R)/2 on both.
class Router {
 public:
  explicit Router(double rate = 48000.0, double crossfade_ms = 10.0) noexcept;
  void set_mode(RouteMode m) noexcept;  // HUYSYNC_RT
  [[nodiscard]] RouteMode mode() const noexcept { return target_; }
  void process(std::span<float> stereo) noexcept;  // HUYSYNC_RT

 private:
  RouteMode current_ = RouteMode::kStereo;
  RouteMode target_ = RouteMode::kStereo;
  std::uint32_t fade_len_;
  std::uint32_t fade_pos_ = 0;
};

// Linear amplitude ramp to a target over a fixed time; a new target restarts the ramp from wherever the
// gain is now, so changes never step.
class GainRamp {
 public:
  explicit GainRamp(double rate = 48000.0, double ramp_ms = 20.0, float initial = 1.0F) noexcept;
  void set_target(float gain) noexcept;            // HUYSYNC_RT
  void process(std::span<float> stereo) noexcept;  // HUYSYNC_RT
  [[nodiscard]] float current() const noexcept { return current_; }
  [[nodiscard]] float target() const noexcept { return target_; }
  [[nodiscard]] bool ramping() const noexcept { return remaining_ > 0; }

 private:
  std::uint32_t ramp_len_;
  float current_;
  float target_;
  float step_ = 0.0F;
  std::uint32_t remaining_ = 0;
};

// Transparent (bit-exact) below `threshold`; above it, a tanh knee that approaches but never reaches full
// scale. Replaces v12's hard clip.
class SoftLimiter {
 public:
  explicit SoftLimiter(float threshold = 0.89F) noexcept : threshold_(threshold) {}
  [[nodiscard]] float apply(float x) const noexcept;
  void process(std::span<float> samples) const noexcept;  // HUYSYNC_RT

 private:
  float threshold_;
};

// TPDF dither and quantisation to `bits` (the result stays float, exactly on the device's grid). bits == 0
// disables it (float devices).
class Dither {
 public:
  explicit Dither(int bits, std::uint32_t seed = 0x9E3779B9U) noexcept;
  void process(std::span<float> samples) noexcept;  // HUYSYNC_RT
  [[nodiscard]] int bits() const noexcept { return bits_; }

 private:
  float next_uniform() noexcept;
  int bits_;
  float lsb_ = 0.0F;
  std::uint32_t state_;
};

}  // namespace huysync::dsp
