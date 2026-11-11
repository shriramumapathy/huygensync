// BiquadEq: up to ten parametric biquad bands (RBJ cookbook), stereo.
// Contract: a settings change is crossfaded over 20 ms between the old and new filter chains, so a change
// never clicks. Disabled bands cost nothing.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe (coefficients are computed
// in place, without allocation).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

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
  explicit BiquadEq(double rate = 48000.0, double crossfade_ms = 20.0) noexcept;
  void set(const EqSettings& s) noexcept;          // HUYSYNC_RT
  void process(std::span<float> stereo) noexcept;  // HUYSYNC_RT
  [[nodiscard]] bool active() const noexcept;

  struct Coeffs {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
  };
  static Coeffs design(const EqBand& b, double rate) noexcept;

 private:
  struct Chain {
    std::array<Coeffs, kMaxEqBands> c{};
    std::array<std::array<float, 4>, kMaxEqBands> z{};  // DF2T state: z1/z2 per channel
    std::uint32_t enabled_mask = 0;
    void run(float& l, float& r) noexcept;
  };
  double rate_;
  std::uint32_t fade_len_;
  std::uint32_t fade_pos_ = 0;
  std::array<Chain, 2> chains_{};
  int active_ = 0;
  EqSettings settings_{};
};

}  // namespace huysync::dsp
