#include "huysync/dsp/crossover.hpp"

#include <array>

namespace huysync::dsp {
namespace {

// A Linkwitz-Riley filter of order 2n is a Butterworth filter of order n, twice. These are the section
// qualities of the Butterworth filters of order 2 and 4.
constexpr std::array<double, 1> kButterworth2{0.70710678118654752};
constexpr std::array<double, 2> kButterworth4{0.54119610014619698, 1.30656296487637653};

std::span<const double> qualities(std::uint8_t slope_db) noexcept {
  if (slope_db == 48) return kButterworth4;
  return kButterworth2;
}

bool in_range(float hz) noexcept { return hz >= kMinCrossoverHz && hz <= kMaxCrossoverHz; }

}  // namespace

Status validate(const CrossoverSettings& s) {
  const bool hp = s.high_pass_hz != 0.0F;
  const bool lp = s.low_pass_hz != 0.0F;
  if ((hp && !in_range(s.high_pass_hz)) || (lp && !in_range(s.low_pass_hz))) {
    return Error{ErrorCode::kOutOfRange, "crossover frequency must be 0 (off) or 20..20000 Hz"};
  }
  if (s.slope_db != 24 && s.slope_db != 48)
    return Error{ErrorCode::kOutOfRange, "crossover slope must be 24 or 48"};
  if (hp && lp && !(s.high_pass_hz < s.low_pass_hz)) {
    return Error{ErrorCode::kOutOfRange, "the high-pass must lie below the low-pass"};
  }
  return ok_status();
}

std::uint32_t crossover_sections(const CrossoverSettings& s, double rate,
                                 BiquadCascade::Sections& sections) noexcept {
  std::size_t n = 0;
  const auto q = qualities(s.slope_db);
  for (int twice = 0; twice < 2; ++twice) {
    for (const double quality : q) {
      if (s.high_pass_hz > 0.0F) sections[n++] = high_pass_section(s.high_pass_hz, quality, rate);
      if (s.low_pass_hz > 0.0F) sections[n++] = low_pass_section(s.low_pass_hz, quality, rate);
    }
  }
  return (1U << n) - 1U;
}

Crossover::Crossover(double rate, double crossfade_ms) noexcept : rate_(rate), cascade_(rate, crossfade_ms) {}

void Crossover::set(const CrossoverSettings& s) noexcept {
  if (s == settings_) return;
  settings_ = s;
  BiquadCascade::Sections sections{};
  const std::uint32_t mask = crossover_sections(s, rate_, sections);
  cascade_.set(sections, mask);
}

}  // namespace huysync::dsp
