// Crossover: a Linkwitz-Riley high-pass and low-pass per output, so one speaker can be the subwoofer and
// the others can be spared the bass they cannot play.
// Contract: the low-pass and the high-pass of one frequency and slope add up to flat magnitude (an
// all-pass), which is what lets a subwoofer and its satellites be split without a hole or a bump. A change
// is crossfaded over 20 ms. With both sides off the samples pass through untouched.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe: set, process.
#pragma once

#include <cstdint>
#include <span>

#include "huysync/dsp/biquad_cascade.hpp"
#include "huysync/util/result.hpp"

namespace huysync::dsp {

struct CrossoverSettings {
  float high_pass_hz = 0.0F;   // 0: off
  float low_pass_hz = 0.0F;    // 0: off
  std::uint8_t slope_db = 24;  // per octave: 24 (fourth order) or 48 (eighth order)
  bool operator==(const CrossoverSettings&) const noexcept = default;
};

inline constexpr float kMinCrossoverHz = 20.0F;
inline constexpr float kMaxCrossoverHz = 20000.0F;

// Each side off or 20 Hz..20 kHz; slope 24 or 48; with both on, the high-pass lies below the low-pass.
Status validate(const CrossoverSettings& s);

// The sections `s` stands for and the mask of those in use (at most eight).
std::uint32_t crossover_sections(const CrossoverSettings& s, double rate,
                                 BiquadCascade::Sections& sections) noexcept;

class Crossover {
 public:
  explicit Crossover(double rate = 48000.0, double crossfade_ms = 20.0) noexcept;
  void set(const CrossoverSettings& s) noexcept;                                // HUYSYNC_RT
  void process(std::span<float> stereo) noexcept { cascade_.process(stereo); }  // HUYSYNC_RT
  [[nodiscard]] bool active() const noexcept { return cascade_.active(); }

 private:
  double rate_;
  BiquadCascade cascade_;
  CrossoverSettings settings_{};
};

}  // namespace huysync::dsp
