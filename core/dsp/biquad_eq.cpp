#include "huysync/dsp/biquad_eq.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace huysync::dsp {

std::string_view to_string(BandType t) noexcept {
  switch (t) {
    case BandType::kPeaking:
      return "peaking";
    case BandType::kLowShelf:
      return "low_shelf";
    case BandType::kHighShelf:
      return "high_shelf";
    case BandType::kLowPass:
      return "low_pass";
    case BandType::kHighPass:
      return "high_pass";
  }
  return "peaking";
}

std::optional<BandType> band_type_from_string(std::string_view s) noexcept {
  for (auto t : {BandType::kPeaking, BandType::kLowShelf, BandType::kHighShelf, BandType::kLowPass,
                 BandType::kHighPass}) {
    if (to_string(t) == s) return t;
  }
  return std::nullopt;
}

Status validate(const EqSettings& s) {
  for (const auto& b : s.bands) {
    if (!b.enabled) continue;
    if (!(b.frequency_hz >= 20.0F && b.frequency_hz <= 20000.0F)) {
      return Error{ErrorCode::kOutOfRange, "EQ frequency must be 20..20000 Hz"};
    }
    if (!(b.q >= 0.1F && b.q <= 20.0F)) return Error{ErrorCode::kOutOfRange, "EQ Q must be 0.1..20"};
    if (!(b.gain_db >= -24.0F && b.gain_db <= 12.0F)) {
      return Error{ErrorCode::kOutOfRange, "EQ gain must be -24..+12 dB"};
    }
  }
  return ok_status();
}

BiquadEq::Coeffs BiquadEq::design(const EqBand& b, double rate) noexcept {
  const double f = std::clamp(static_cast<double>(b.frequency_hz), 10.0, rate * 0.49);
  const double w0 = 2.0 * std::numbers::pi * f / rate;
  const double cw = std::cos(w0);
  const double sw = std::sin(w0);
  const double q = std::max(0.05, static_cast<double>(b.q));
  const double alpha = sw / (2.0 * q);
  const double a = std::pow(10.0, static_cast<double>(b.gain_db) / 40.0);
  double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
  switch (b.type) {
    case BandType::kPeaking:
      b0 = 1 + alpha * a;
      b1 = -2 * cw;
      b2 = 1 - alpha * a;
      a0 = 1 + alpha / a;
      a1 = -2 * cw;
      a2 = 1 - alpha / a;
      break;
    case BandType::kLowShelf: {
      const double s = 2 * std::sqrt(a) * alpha;
      b0 = a * ((a + 1) - (a - 1) * cw + s);
      b1 = 2 * a * ((a - 1) - (a + 1) * cw);
      b2 = a * ((a + 1) - (a - 1) * cw - s);
      a0 = (a + 1) + (a - 1) * cw + s;
      a1 = -2 * ((a - 1) + (a + 1) * cw);
      a2 = (a + 1) + (a - 1) * cw - s;
      break;
    }
    case BandType::kHighShelf: {
      const double s = 2 * std::sqrt(a) * alpha;
      b0 = a * ((a + 1) + (a - 1) * cw + s);
      b1 = -2 * a * ((a - 1) + (a + 1) * cw);
      b2 = a * ((a + 1) + (a - 1) * cw - s);
      a0 = (a + 1) - (a - 1) * cw + s;
      a1 = 2 * ((a - 1) - (a + 1) * cw);
      a2 = (a + 1) - (a - 1) * cw - s;
      break;
    }
    case BandType::kLowPass:
      b0 = (1 - cw) / 2;
      b1 = 1 - cw;
      b2 = (1 - cw) / 2;
      a0 = 1 + alpha;
      a1 = -2 * cw;
      a2 = 1 - alpha;
      break;
    case BandType::kHighPass:
      b0 = (1 + cw) / 2;
      b1 = -(1 + cw);
      b2 = (1 + cw) / 2;
      a0 = 1 + alpha;
      a1 = -2 * cw;
      a2 = 1 - alpha;
      break;
  }
  return Coeffs{b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0};
}

BiquadEq::BiquadEq(double rate, double crossfade_ms) noexcept : rate_(rate), cascade_(rate, crossfade_ms) {}

void BiquadEq::set(const EqSettings& s) noexcept {
  if (s == settings_) return;
  settings_ = s;
  BiquadCascade::Sections sections{};
  std::uint32_t mask = 0;
  for (std::size_t i = 0; i < kMaxEqBands; ++i) {
    if (!s.bands[i].enabled) continue;
    sections[i] = design(s.bands[i], rate_);
    mask |= 1U << i;
  }
  cascade_.set(sections, mask);
}

}  // namespace huysync::dsp
