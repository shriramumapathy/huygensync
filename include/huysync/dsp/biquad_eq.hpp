// BiquadEq: up to ten parametric biquad bands (RBJ cookbook), stereo.
// Contract: a settings change is crossfaded over 20 ms between the old and new filter chains, so a change
// never clicks. Disabled bands cost nothing.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe (coefficients are computed
// in place, without allocation). The filtering itself is BiquadCascade.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "huysync/dsp/biquad_cascade.hpp"
#include "huysync/util/result.hpp"

namespace huysync::dsp {

enum class BandType : std::uint8_t { kPeaking, kLowShelf, kHighShelf, kLowPass, kHighPass };

std::string_view to_string(BandType t) noexcept;
std::optional<BandType> band_type_from_string(std::string_view s) noexcept;

struct EqBand {
  bool enabled = false;
  BandType type = BandType::kPeaking;
  float frequency_hz = 1000.0F;
  float q = 0.707F;
  float gain_db = 0.0F;
  bool operator==(const EqBand&) const noexcept = default;
};

inline constexpr std::size_t kMaxEqBands = 10;

struct EqSettings {
  std::array<EqBand, kMaxEqBands> bands{};
  bool operator==(const EqSettings&) const noexcept = default;
};

// Range check for settings that came from outside: 20 Hz..20 kHz, Q 0.1..20, gain -24..+12 dB.
Status validate(const EqSettings& s);

class BiquadEq {
 public:
  using Coeffs = BiquadCoeffs;

  explicit BiquadEq(double rate = 48000.0, double crossfade_ms = 20.0) noexcept;
  void set(const EqSettings& s) noexcept;                                       // HUYSYNC_RT
  void process(std::span<float> stereo) noexcept { cascade_.process(stereo); }  // HUYSYNC_RT
  [[nodiscard]] bool active() const noexcept { return cascade_.active(); }

  static Coeffs design(const EqBand& b, double rate) noexcept;

 private:
  double rate_;
  BiquadCascade cascade_;
  EqSettings settings_{};
};

}  // namespace huysync::dsp
