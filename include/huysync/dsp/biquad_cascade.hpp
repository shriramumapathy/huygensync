// BiquadCascade: up to ten second-order sections in series, stereo. The building block of the equaliser
// and of the crossover.
// Contract: a new set of sections is crossfaded in over 20 ms against the old one, so a change never
// clicks. Sections that are off cost nothing. Coefficients and state are double: at 48 kHz a 20 Hz filter
// has poles so close to 1 that single precision moves its gain by tenths of a decibel.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe: no allocation.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace huysync::dsp {

// y[n] = b0 x[n] + b1 x[n-1] + b2 x[n-2] - a1 y[n-1] - a2 y[n-2]
struct BiquadCoeffs {
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
};

// Gain of one section at `hz`, in decibels.
double magnitude_db(const BiquadCoeffs& c, double hz, double rate) noexcept;

// Butterworth-style low-pass and high-pass sections of quality `q` (RBJ cookbook).
BiquadCoeffs low_pass_section(double hz, double q, double rate) noexcept;
BiquadCoeffs high_pass_section(double hz, double q, double rate) noexcept;

inline constexpr std::size_t kMaxSections = 10;

class BiquadCascade {
 public:
  using Sections = std::array<BiquadCoeffs, kMaxSections>;

  explicit BiquadCascade(double rate = 48000.0, double crossfade_ms = 20.0) noexcept;
  // Bit i of `mask` switches section i on. HUYSYNC_RT
  void set(const Sections& sections, std::uint32_t mask) noexcept;
  void process(std::span<float> stereo) noexcept;  // HUYSYNC_RT
  [[nodiscard]] bool active() const noexcept;

 private:
  struct Chain {
    Sections c{};
    std::array<std::array<double, 4>, kMaxSections> z{};  // DF2T state: z1/z2 per channel
    std::uint32_t mask = 0;
    void run(double& l, double& r) noexcept;
  };
  std::uint32_t fade_len_;
  std::uint32_t fade_pos_ = 0;
  std::array<Chain, 2> chains_{};
  int active_ = 0;
};

}  // namespace huysync::dsp
