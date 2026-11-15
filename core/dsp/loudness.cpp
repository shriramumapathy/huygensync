#include "huysync/dsp/loudness.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace huysync::dsp {
namespace {

constexpr double kAbsoluteGate = -70.0;
constexpr double kRelativeGate = -10.0;  // BS.1770, for the integrated loudness
constexpr double kFollowGate =
    -20.0;  // the normaliser ignores moments this far under the short-term loudness
constexpr double kTimeConstantS = 3.0;
constexpr double kStepS = 0.1;

double lufs(double mean_square) {
  return mean_square > 0.0 ? -0.691 + 10.0 * std::log10(mean_square)
                           : -std::numeric_limits<double>::infinity();
}

}  // namespace

Status validate(const LoudnessSettings& s) {
  if (!std::isfinite(s.target_lufs) || s.target_lufs < -40.0F || s.target_lufs > -5.0F)
    return Error{ErrorCode::kOutOfRange, "target must be within -40..-5 LUFS"};
  return ok_status();
}

// Coefficients as libebur128 derives them for any rate (at 48 kHz they are the ones printed in BS.1770).
KWeighting::KWeighting(double rate) noexcept {
  {
    const double f0 = 1681.974450955533;
    const double g = 3.999843853973347;
    const double q = 0.7071752369554196;
    const double k = std::tan(std::numbers::pi * f0 / rate);
    const double vh = std::pow(10.0, g / 20.0);
    const double vb = std::pow(vh, 0.4996667741545416);
    const double a0 = 1.0 + k / q + k * k;
    c1_ = {(vh + vb * k / q + k * k) / a0, 2.0 * (k * k - vh) / a0, (vh - vb * k / q + k * k) / a0,
           2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
  }
  {
    const double f0 = 38.13547087602444;
    const double q = 0.5003270373238773;
    const double k = std::tan(std::numbers::pi * f0 / rate);
    const double a0 = 1.0 + k / q + k * k;
    c2_ = {1.0, -2.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0};
  }
}

double KWeighting::process(double x) noexcept {
  // Transposed direct form II, twice.
  const double y1 = c1_[0] * x + s1_[0];
  s1_[0] = c1_[1] * x - c1_[3] * y1 + s1_[1];
  s1_[1] = c1_[2] * x - c1_[4] * y1;
  const double y2 = c2_[0] * y1 + s2_[0];
  s2_[0] = c2_[1] * y1 - c2_[3] * y2 + s2_[1];
  s2_[1] = c2_[2] * y1 - c2_[4] * y2;
  return y2;
}

double integrated_loudness(std::span<const float> stereo, double rate) {
  std::array<KWeighting, 2> k{KWeighting(rate), KWeighting(rate)};
  const auto step = static_cast<std::size_t>(rate * kStepS);
  std::vector<double> steps;
  double sum = 0.0;
  std::size_t n = 0;
  for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
    const double l = k[0].process(stereo[i]);
    const double r = k[1].process(stereo[i + 1]);
    sum += l * l + r * r;
    if (++n == step) {
      steps.push_back(sum / static_cast<double>(step));
      sum = 0.0;
      n = 0;
    }
  }
  std::vector<double> blocks;  // 400 ms, overlapping by 75 %
  for (std::size_t i = 3; i < steps.size(); ++i)
    blocks.push_back((steps[i] + steps[i - 1] + steps[i - 2] + steps[i - 3]) / 4.0);
  const auto gated_mean = [&](double gate) {
    double s = 0.0;
    std::size_t c = 0;
    for (const double b : blocks) {
      if (lufs(b) > gate) {
        s += b;
        ++c;
      }
    }
    return c == 0 ? 0.0 : s / static_cast<double>(c);
  };
  const double ungated = gated_mean(kAbsoluteGate);
  if (ungated <= 0.0) return -std::numeric_limits<double>::infinity();
  return lufs(gated_mean(std::max(kAbsoluteGate, lufs(ungated) + kRelativeGate)));
}

LoudnessNormalizer::LoudnessNormalizer(double rate) noexcept
    : k_{KWeighting(rate), KWeighting(rate)}, step_frames_(static_cast<std::size_t>(rate * kStepS)) {}

void LoudnessNormalizer::set(const LoudnessSettings& s) noexcept {
  if (s.enabled && (!s_.enabled || s.target_lufs != s_.target_lufs)) {
    // Start neutral: the estimate is the target until the source has been heard.
    estimate_ = s.target_lufs;
    steps_seen_ = 0;
  }
  s_ = s;
}

void LoudnessNormalizer::end_of_step() noexcept {
  last_steps_[steps_seen_ % last_steps_.size()] = step_energy_ / static_cast<double>(step_frames_);
  ++steps_seen_;
  step_energy_ = 0.0;
  in_step_ = 0;
  constexpr std::size_t kMomentarySteps = 4;
  if (steps_seen_ < kMomentarySteps) return;
  const std::size_t n = std::min(steps_seen_, last_steps_.size());
  double momentary_sum = 0.0;
  double short_sum = 0.0;
  for (std::size_t i = 0; i < n; ++i) {
    const double e = last_steps_[(steps_seen_ - 1 - i) % last_steps_.size()];
    if (i < kMomentarySteps) momentary_sum += e;
    short_sum += e;
  }
  const double momentary = lufs(momentary_sum / static_cast<double>(kMomentarySteps));
  const double short_term = lufs(short_sum / static_cast<double>(n));
  if (momentary > kAbsoluteGate && momentary > short_term + kFollowGate) {
    estimate_ += (short_term - estimate_) * (1.0 - std::exp(-kStepS / kTimeConstantS));
  }
  gain_db_ = std::clamp(static_cast<double>(s_.target_lufs) - estimate_, kMinGainDb, kMaxGainDb);
  gain_step_ = (std::pow(10.0, gain_db_ / 20.0) - gain_) / static_cast<double>(step_frames_);
}

void LoudnessNormalizer::process(std::span<float> stereo) noexcept {
  if (!s_.enabled) return;
  for (std::size_t i = 0; i + 1 < stereo.size(); i += 2) {
    const double l = k_[0].process(stereo[i]);
    const double r = k_[1].process(stereo[i + 1]);
    step_energy_ += l * l + r * r;
    gain_ += gain_step_;
    stereo[i] = static_cast<float>(stereo[i] * gain_);
    stereo[i + 1] = static_cast<float>(stereo[i + 1] * gain_);
    if (++in_step_ == step_frames_) end_of_step();
  }
}

}  // namespace huysync::dsp
