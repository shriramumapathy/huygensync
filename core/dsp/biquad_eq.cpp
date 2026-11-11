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
  return Coeffs{static_cast<float>(b0 / a0), static_cast<float>(b1 / a0), static_cast<float>(b2 / a0),
                static_cast<float>(a1 / a0), static_cast<float>(a2 / a0)};
}

BiquadEq::BiquadEq(double rate, double crossfade_ms) noexcept
    : rate_(rate), fade_len_(static_cast<std::uint32_t>(std::max(1.0, rate * crossfade_ms / 1000.0))) {}

bool BiquadEq::active() const noexcept {
  return chains_[static_cast<std::size_t>(active_)].enabled_mask != 0 || fade_pos_ > 0;
}

void BiquadEq::set(const EqSettings& s) noexcept {
  if (s == settings_) return;
  settings_ = s;
  if (fade_pos_ > 0) active_ = 1 - active_;  // finish a running fade at once
  Chain& next = chains_[static_cast<std::size_t>(1 - active_)];
  const Chain& cur = chains_[static_cast<std::size_t>(active_)];
  next.enabled_mask = 0;
  for (std::size_t i = 0; i < kMaxEqBands; ++i) {
    if (s.bands[i].enabled) {
      next.c[i] = design(s.bands[i], rate_);
      next.enabled_mask |= 1U << i;
    }
    // Start from the current state so the new chain does not begin from silence.
    next.z[i] = cur.z[i];
  }
  fade_pos_ = fade_len_;
}

void BiquadEq::Chain::run(float& l, float& r) noexcept {
  for (std::size_t i = 0; i < kMaxEqBands; ++i) {
    if ((enabled_mask & (1U << i)) == 0) continue;
    const Coeffs& k = c[i];
    auto& s = z[i];
    const float yl = k.b0 * l + s[0];
    s[0] = k.b1 * l - k.a1 * yl + s[1];
    s[1] = k.b2 * l - k.a2 * yl;
    const float yr = k.b0 * r + s[2];
    s[2] = k.b1 * r - k.a1 * yr + s[3];
    s[3] = k.b2 * r - k.a2 * yr;
    l = yl;
    r = yr;
  }
}

void BiquadEq::process(std::span<float> stereo) noexcept {
  if (!active()) return;
  const std::size_t frames = stereo.size() / 2;
  Chain& cur = chains_[static_cast<std::size_t>(active_)];
  Chain& next = chains_[static_cast<std::size_t>(1 - active_)];
  for (std::size_t i = 0; i < frames; ++i) {
    float l = stereo[2 * i];
    float r = stereo[2 * i + 1];
    if (fade_pos_ > 0) {
      float nl = l;
      float nr = r;
      next.run(nl, nr);
      cur.run(l, r);
      const float a = static_cast<float>(fade_pos_) / static_cast<float>(fade_len_);
      l = a * l + (1.0F - a) * nl;
      r = a * r + (1.0F - a) * nr;
      if (--fade_pos_ == 0) active_ = 1 - active_;
      // `cur`/`next` references stay valid; after the swap the loop continues with the new roles below.
      if (fade_pos_ == 0) {
        stereo[2 * i] = l;
        stereo[2 * i + 1] = r;
        process(stereo.subspan(2 * (i + 1)));
        return;
      }
    } else {
      cur.run(l, r);
    }
    stereo[2 * i] = l;
    stereo[2 * i + 1] = r;
  }
}

}  // namespace huysync::dsp
