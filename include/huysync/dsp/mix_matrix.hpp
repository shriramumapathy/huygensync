// MixMatrix: how much of each source channel one output's two channels play, with balance and polarity.
//   out_left  = ll * in_left + lr * in_right
//   out_right = rl * in_left + rr * in_right
// Balance then turns one side down (centre leaves both at unity), and polarity flips the sign of both.
// Contract: a change of settings is ramped linearly over 20 ms per coefficient, so it never steps. With
// the identity matrix, centre balance and normal polarity the samples pass through bit-exact.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe: set, process. No allocation.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>

#include "huysync/dsp/processors.hpp"
#include "huysync/util/result.hpp"

namespace huysync::dsp {

inline constexpr float kMaxMixCoefficient = 1.0F;  // each of the four, either sign

struct MixSettings {
  float ll = 1.0F;
  float lr = 0.0F;
  float rl = 0.0F;
  float rr = 1.0F;
  float balance = 0.0F;  // -1: left side only .. 0: centre .. +1: right side only
  bool inverted = false;
  bool operator==(const MixSettings&) const noexcept = default;
};

Status validate(const MixSettings& s);

// The four route names are matrices: stereo, left (the left channel on both sides), right, mono.
MixSettings mix_preset(RouteMode m) noexcept;
// The route whose matrix `s` has; nullopt for any other matrix. Balance and polarity do not count.
std::optional<RouteMode> route_of(const MixSettings& s) noexcept;

// The four coefficients actually applied, in the order ll, lr, rl, rr.
std::array<float, 4> effective_coefficients(const MixSettings& s) noexcept;

class MixMatrix {
 public:
  explicit MixMatrix(double rate = 48000.0, double ramp_ms = 20.0) noexcept;
  void set(const MixSettings& s) noexcept;         // HUYSYNC_RT
  void process(std::span<float> stereo) noexcept;  // HUYSYNC_RT
  [[nodiscard]] bool ramping() const noexcept { return remaining_ > 0; }

 private:
  std::uint32_t ramp_len_;
  std::array<float, 4> current_{1.0F, 0.0F, 0.0F, 1.0F};
  std::array<float, 4> target_{1.0F, 0.0F, 0.0F, 1.0F};
  std::array<float, 4> step_{};
  std::uint32_t remaining_ = 0;
  bool identity_ = true;
};

}  // namespace huysync::dsp
