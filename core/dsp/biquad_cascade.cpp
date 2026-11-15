#include "huysync/dsp/biquad_cascade.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

namespace huysync::dsp {
namespace {

struct Prototype {
  double cw;
  double alpha;
};

Prototype prototype(double hz, double q, double rate) noexcept {
  const double f = std::clamp(hz, 10.0, rate * 0.49);
  const double w0 = 2.0 * std::numbers::pi * f / rate;
  return {std::cos(w0), std::sin(w0) / (2.0 * std::max(0.05, q))};
}

}  // namespace

double magnitude_db(const BiquadCoeffs& c, double hz, double rate) noexcept {
  const double w = 2.0 * std::numbers::pi * hz / rate;
  const std::complex<double> z1 = std::polar(1.0, -w);
  const std::complex<double> z2 = z1 * z1;
  const double h = std::abs((c.b0 + c.b1 * z1 + c.b2 * z2) / (1.0 + c.a1 * z1 + c.a2 * z2));
  return 20.0 * std::log10(std::max(h, 1e-12));
}

BiquadCoeffs low_pass_section(double hz, double q, double rate) noexcept {
  const auto [cw, alpha] = prototype(hz, q, rate);
  const double a0 = 1 + alpha;
  return {(1 - cw) / 2 / a0, (1 - cw) / a0, (1 - cw) / 2 / a0, -2 * cw / a0, (1 - alpha) / a0};
}

BiquadCoeffs high_pass_section(double hz, double q, double rate) noexcept {
  const auto [cw, alpha] = prototype(hz, q, rate);
  const double a0 = 1 + alpha;
  return {(1 + cw) / 2 / a0, -(1 + cw) / a0, (1 + cw) / 2 / a0, -2 * cw / a0, (1 - alpha) / a0};
}

BiquadCascade::BiquadCascade(double rate, double crossfade_ms) noexcept
    : fade_len_(static_cast<std::uint32_t>(std::max(1.0, rate * crossfade_ms / 1000.0))) {}

bool BiquadCascade::active() const noexcept {
  return chains_[static_cast<std::size_t>(active_)].mask != 0 || fade_pos_ > 0;
}

void BiquadCascade::set(const Sections& sections, std::uint32_t mask) noexcept {
  if (fade_pos_ > 0) active_ = 1 - active_;  // finish a running fade at once
  Chain& next = chains_[static_cast<std::size_t>(1 - active_)];
  const Chain& cur = chains_[static_cast<std::size_t>(active_)];
  next.c = sections;
  next.mask = mask;
  // Start from the current state so the new chain does not begin from silence.
  next.z = cur.z;
  fade_pos_ = fade_len_;
}

void BiquadCascade::Chain::run(double& l, double& r) noexcept {
  for (std::size_t i = 0; i < kMaxSections; ++i) {
    if ((mask & (1U << i)) == 0) continue;
    const BiquadCoeffs& k = c[i];
    auto& s = z[i];
    const double yl = k.b0 * l + s[0];
    s[0] = k.b1 * l - k.a1 * yl + s[1];
    s[1] = k.b2 * l - k.a2 * yl;
    const double yr = k.b0 * r + s[2];
    s[2] = k.b1 * r - k.a1 * yr + s[3];
    s[3] = k.b2 * r - k.a2 * yr;
    l = yl;
    r = yr;
  }
}

void BiquadCascade::process(std::span<float> stereo) noexcept {
  if (!active()) return;
  const std::size_t frames = stereo.size() / 2;
  for (std::size_t i = 0; i < frames; ++i) {
    Chain& cur = chains_[static_cast<std::size_t>(active_)];
    double l = stereo[2 * i];
    double r = stereo[2 * i + 1];
    if (fade_pos_ > 0) {
      Chain& next = chains_[static_cast<std::size_t>(1 - active_)];
      double nl = l;
      double nr = r;
      next.run(nl, nr);
      cur.run(l, r);
      const double a = static_cast<double>(fade_pos_) / static_cast<double>(fade_len_);
      l = a * l + (1.0 - a) * nl;
      r = a * r + (1.0 - a) * nr;
      if (--fade_pos_ == 0) active_ = 1 - active_;
    } else {
      cur.run(l, r);
    }
    stereo[2 * i] = static_cast<float>(l);
    stereo[2 * i + 1] = static_cast<float>(r);
  }
}

}  // namespace huysync::dsp
