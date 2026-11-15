#include "huysync/dsp/compressor.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace huysync::dsp {
namespace {

constexpr double kFloorDb = -120.0;
// The detector follows peaks at once and falls with this time constant: a steady tone reads as its peak.
constexpr double kDetectorReleaseMs = 50.0;

double coef(double ms, double rate) { return std::exp(-1.0 / (std::max(ms, 0.01) * 1e-3 * rate)); }

bool within(float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; }

}  // namespace

CompressorSettings night_mode() noexcept {
  CompressorSettings s;
  s.enabled = true;
  s.threshold_db = -30.0F;
  s.ratio = 4.0F;
  s.knee_db = 10.0F;
  s.attack_ms = 5.0F;
  s.release_ms = 300.0F;
  s.makeup_db = 9.0F;
  return s;
}

Status validate(const CompressorSettings& s) {
  if (!within(s.threshold_db, -60.0F, 0.0F))
    return Error{ErrorCode::kOutOfRange, "threshold must be within -60..0 dB"};
  if (!within(s.ratio, 1.0F, 20.0F)) return Error{ErrorCode::kOutOfRange, "ratio must be within 1..20"};
  if (!within(s.knee_db, 0.0F, 24.0F)) return Error{ErrorCode::kOutOfRange, "knee must be within 0..24 dB"};
  if (!within(s.attack_ms, 0.1F, 200.0F))
    return Error{ErrorCode::kOutOfRange, "attack must be within 0.1..200 ms"};
  if (!within(s.release_ms, 5.0F, 3000.0F))
    return Error{ErrorCode::kOutOfRange, "release must be within 5..3000 ms"};
  if (!within(s.makeup_db, 0.0F, 24.0F))
    return Error{ErrorCode::kOutOfRange, "makeup must be within 0..24 dB"};
  return ok_status();
}

double static_curve_db(const CompressorSettings& s, double x) noexcept {
  const double t = s.threshold_db;
  const double w = s.knee_db;
  const double slope = 1.0 / s.ratio - 1.0;
  double y = x;
  if (w > 0.0 && std::abs(x - t) <= w / 2.0) {
    const double d = x - t + w / 2.0;
    y = x + slope * d * d / (2.0 * w);
  } else if (x > t) {
    y = t + (x - t) / s.ratio;
  }
  return y + s.makeup_db;
}

Compressor::Compressor(double rate) noexcept
    : rate_(rate), detector_release_(coef(kDetectorReleaseMs, rate)) {
  set(CompressorSettings{});
}

void Compressor::set(const CompressorSettings& s) noexcept {
  if (s.enabled && !s_.enabled) reset();  // start from no reduction, not from an old state
  s_ = s;
  attack_coef_ = coef(s.attack_ms, rate_);
  release_coef_ = coef(s.release_ms, rate_);
  makeup_ = std::pow(10.0, s.makeup_db / 20.0);
}

void Compressor::reset() noexcept {
  envelope_ = 0.0;
  reduction_db_ = 0.0;
}

float Compressor::process(std::span<float> stereo) noexcept {
  if (!s_.enabled) return 1.0F;
  double least = 1.0;
  for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
    const double peak = std::max(std::abs(stereo[i]), std::abs(stereo[i + 1]));
    envelope_ = peak > envelope_ ? peak : envelope_ * detector_release_;
    const double level_db = envelope_ > 0.0 ? std::max(20.0 * std::log10(envelope_), kFloorDb) : kFloorDb;
    const double want_db = static_curve_db(s_, level_db) - s_.makeup_db - level_db;  // <= 0
    // More reduction is reached with the attack time, less with the release time.
    const double c = want_db < reduction_db_ ? attack_coef_ : release_coef_;
    reduction_db_ = want_db + c * (reduction_db_ - want_db);
    const double g = std::pow(10.0, reduction_db_ / 20.0);
    least = std::min(least, g);
    stereo[i] = static_cast<float>(stereo[i] * g * makeup_);
    stereo[i + 1] = static_cast<float>(stereo[i + 1] * g * makeup_);
  }
  return static_cast<float>(least);
}

}  // namespace huysync::dsp
