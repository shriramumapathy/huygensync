#include "huysync/dsp/processors.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::dsp {
namespace {

void route_frame(RouteMode m, float l, float r, float& out_l, float& out_r) noexcept {
  switch (m) {
    case RouteMode::kStereo:
      out_l = l;
      out_r = r;
      return;
    case RouteMode::kLeft:
      out_l = l;
      out_r = l;
      return;
    case RouteMode::kRight:
      out_l = r;
      out_r = r;
      return;
    case RouteMode::kMono: {
      const float m2 = 0.5F * (l + r);
      out_l = m2;
      out_r = m2;
      return;
    }
  }
}

}  // namespace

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

Router::Router(double rate, double crossfade_ms) noexcept
    : fade_len_(static_cast<std::uint32_t>(std::max(1.0, rate * crossfade_ms / 1000.0))) {}

void Router::set_mode(RouteMode m) noexcept {
  if (m == target_) return;
  if (fade_pos_ > 0) current_ = target_;  // a change during a fade: finish the old fade at once
  target_ = m;
  fade_pos_ = current_ == target_ ? 0 : fade_len_;
}

void Router::process(std::span<float> stereo) noexcept {
  const std::size_t frames = stereo.size() / 2;
  for (std::size_t i = 0; i < frames; ++i) {
    const float l = stereo[2 * i];
    const float r = stereo[2 * i + 1];
    float nl = 0.0F;
    float nr = 0.0F;
    route_frame(target_, l, r, nl, nr);
    if (fade_pos_ > 0) {
      float ol = 0.0F;
      float orr = 0.0F;
      route_frame(current_, l, r, ol, orr);
      // Weight of the old mode; reaches 0 on the last fade frame, so a 1-frame fade is an instant switch.
      const float a = static_cast<float>(fade_pos_ - 1) / static_cast<float>(fade_len_);
      nl = a * ol + (1.0F - a) * nl;
      nr = a * orr + (1.0F - a) * nr;
      if (--fade_pos_ == 0) current_ = target_;
    }
    stereo[2 * i] = nl;
    stereo[2 * i + 1] = nr;
  }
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

void SoftLimiter::process(std::span<float> samples) const noexcept {
  for (float& s : samples) s = apply(s);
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
