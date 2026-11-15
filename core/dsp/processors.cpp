#include "huysync/dsp/processors.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::dsp {
std::string_view to_string(RouteMode m) noexcept {
  switch (m) {
    case RouteMode::kStereo:
      return "stereo";
    case RouteMode::kLeft:
      return "left";
    case RouteMode::kRight:
      return "right";
    case RouteMode::kMono:
      return "mono";
  }
  return "stereo";
}

std::optional<RouteMode> route_mode_from_string(std::string_view s) noexcept {
  for (auto m : {RouteMode::kStereo, RouteMode::kLeft, RouteMode::kRight, RouteMode::kMono}) {
    if (to_string(m) == s) return m;
  }
  return std::nullopt;
}

GainRamp::GainRamp(double rate, double ramp_ms, float initial) noexcept
    : ramp_len_(static_cast<std::uint32_t>(std::max(1.0, rate * ramp_ms / 1000.0))),
      current_(initial),
      target_(initial) {}

void GainRamp::set_target(float gain) noexcept {
  if (!std::isfinite(gain)) return;
  if (gain == target_) return;
  target_ = gain;
  remaining_ = ramp_len_;
  step_ = (target_ - current_) / static_cast<float>(ramp_len_);
}

void GainRamp::jump(float gain) noexcept {
  if (!std::isfinite(gain)) return;
  current_ = gain;
  target_ = gain;
  step_ = 0.0F;
  remaining_ = 0;
}

void GainRamp::process(std::span<float> stereo) noexcept {
  const std::size_t frames = stereo.size() / 2;
  std::size_t i = 0;
  for (; i < frames && remaining_ > 0; ++i) {
    current_ += step_;
    if (--remaining_ == 0) current_ = target_;
    stereo[2 * i] *= current_;
    stereo[2 * i + 1] *= current_;
  }
  if (current_ == 1.0F) return;  // unity: leave the rest bit-exact
  for (; i < frames; ++i) {
    stereo[2 * i] *= current_;
    stereo[2 * i + 1] *= current_;
  }
}

float SoftLimiter::apply(float x) const noexcept {
  const float a = std::abs(x);
  if (a <= threshold_) return x;
  if (!std::isfinite(x)) return 0.0F;
  const float room = 1.0F - threshold_;
  const float y = threshold_ + room * std::tanh((a - threshold_) / room);
  // tanh rounds to 1 for large inputs in float; keep strictly below full scale.
  const float capped = std::min(y, 0.99999994F);
  return x < 0.0F ? -capped : capped;
}

float SoftLimiter::process(std::span<float> samples) const noexcept {
  float least = 1.0F;
  for (float& s : samples) {
    const float in = std::abs(s);
    if (in <= threshold_) continue;  // untouched, bit-exact
    s = apply(s);
    least = std::min(least, std::abs(s) / in);
  }
  return std::isfinite(least) ? least : 0.0F;
}

Dither::Dither(int bits, std::uint32_t seed) noexcept : bits_(bits), state_(seed == 0 ? 1U : seed) {
  if (bits_ > 0 && bits_ < 32) lsb_ = static_cast<float>(std::ldexp(1.0, 1 - bits_));
}

float Dither::next_uniform() noexcept {
  // xorshift32: deterministic, allocation-free.
  state_ ^= state_ << 13U;
  state_ ^= state_ >> 17U;
  state_ ^= state_ << 5U;
  return static_cast<float>(state_) * (1.0F / 4294967296.0F);
}

void Dither::process(std::span<float> samples) noexcept {
  if (lsb_ == 0.0F) return;
  const float scale = 1.0F / lsb_;
  for (float& s : samples) {
    const float tpdf = (next_uniform() - next_uniform()) * lsb_;
    s = std::nearbyint((s + tpdf) * scale) * lsb_;
  }
}

}  // namespace huysync::dsp
