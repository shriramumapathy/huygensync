#include "huysync/dsp/mix_matrix.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::dsp {
namespace {
constexpr std::array<float, 4> kIdentity{1.0F, 0.0F, 0.0F, 1.0F};
}  // namespace

Status validate(const MixSettings& s) {
  for (const float c : {s.ll, s.lr, s.rl, s.rr}) {
    if (!std::isfinite(c) || std::abs(c) > kMaxMixCoefficient) {
      return Error{ErrorCode::kOutOfRange, "matrix coefficients must be within -1..1"};
    }
  }
  if (!std::isfinite(s.balance) || std::abs(s.balance) > 1.0F) {
    return Error{ErrorCode::kOutOfRange, "balance must be within -1..1"};
  }
  return ok_status();
}

MixSettings mix_preset(RouteMode m) noexcept {
  switch (m) {
    case RouteMode::kStereo:
      return MixSettings{1.0F, 0.0F, 0.0F, 1.0F};
    case RouteMode::kLeft:
      return MixSettings{1.0F, 0.0F, 1.0F, 0.0F};
    case RouteMode::kRight:
      return MixSettings{0.0F, 1.0F, 0.0F, 1.0F};
    case RouteMode::kMono:
      return MixSettings{0.5F, 0.5F, 0.5F, 0.5F};
  }
  return MixSettings{};
}

std::optional<RouteMode> route_of(const MixSettings& s) noexcept {
  for (auto m : {RouteMode::kStereo, RouteMode::kLeft, RouteMode::kRight, RouteMode::kMono}) {
    const MixSettings p = mix_preset(m);
    if (p.ll == s.ll && p.lr == s.lr && p.rl == s.rl && p.rr == s.rr) return m;
  }
  return std::nullopt;
}

std::array<float, 4> effective_coefficients(const MixSettings& s) noexcept {
  const float sign = s.inverted ? -1.0F : 1.0F;
  const float left = sign * std::min(1.0F, 1.0F - s.balance);
  const float right = sign * std::min(1.0F, 1.0F + s.balance);
  return {s.ll * left, s.lr * left, s.rl * right, s.rr * right};
}

MixMatrix::MixMatrix(double rate, double ramp_ms) noexcept
    : ramp_len_(static_cast<std::uint32_t>(std::max(1.0, rate * ramp_ms / 1000.0))) {}

void MixMatrix::set(const MixSettings& s) noexcept {
  const auto next = effective_coefficients(s);
  for (const float c : next) {
    if (!std::isfinite(c)) return;
  }
  if (next == target_) return;
  target_ = next;
  remaining_ = ramp_len_;
  for (std::size_t k = 0; k < 4; ++k) step_[k] = (target_[k] - current_[k]) / static_cast<float>(ramp_len_);
  identity_ = false;
}

void MixMatrix::process(std::span<float> stereo) noexcept {
  if (identity_) return;  // bit-exact
  const std::size_t frames = stereo.size() / 2;
  for (std::size_t i = 0; i < frames; ++i) {
    if (remaining_ > 0) {
      // Counted back from the target, not added up: rounding cannot build into a step at the end.
      --remaining_;
      for (std::size_t k = 0; k < 4; ++k) {
        current_[k] = target_[k] - step_[k] * static_cast<float>(remaining_);
      }
      if (remaining_ == 0) {
        if (current_ == kIdentity) {
          identity_ = true;
          return;  // the frames from here on pass unchanged
        }
      }
    }
    const float l = stereo[2 * i];
    const float r = stereo[2 * i + 1];
    stereo[2 * i] = current_[0] * l + current_[1] * r;
    stereo[2 * i + 1] = current_[2] * l + current_[3] * r;
  }
}

}  // namespace huysync::dsp
