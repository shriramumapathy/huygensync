#include "huysync/dsp/meter.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::dsp {
namespace {
constexpr double kPeakFallDbPerSecond = 20.0 / 1.7;
constexpr double kRmsSeconds = 0.3;
}  // namespace

Meter::Meter(double rate) noexcept : rate_(rate > 0.0 ? rate : 48000.0) {}

void Meter::process(std::span<const float> stereo, float limiter_gain, float compressor_gain) noexcept {
  const std::size_t frames = stereo.size() / 2;
  if (frames == 0) return;
  const double seconds = static_cast<double>(frames) / rate_;
  const auto fall = static_cast<float>(std::pow(10.0, -kPeakFallDbPerSecond * seconds / 20.0));
  const double keep = std::exp(-seconds / kRmsSeconds);
  std::array<float, 2> peak{};
  std::array<double, 2> square{};
  for (std::size_t i = 0; i < frames; ++i) {
    const float l = stereo[2 * i];
    const float r = stereo[2 * i + 1];
    peak[0] = std::max(peak[0], std::abs(l));
    peak[1] = std::max(peak[1], std::abs(r));
    square[0] += static_cast<double>(l) * l;
    square[1] += static_cast<double>(r) * r;
    ring_[ring_pos_] = 0.5F * (l + r);
    ring_pos_ = (ring_pos_ + 1) % kScopeFrames;
  }
  for (std::size_t c = 0; c < 2; ++c) {
    reading_.peak[c] = std::max(peak[c], reading_.peak[c] * fall);
    mean_square_[c] = keep * mean_square_[c] + (1.0 - keep) * square[c] / static_cast<double>(frames);
    reading_.rms[c] = static_cast<float>(std::sqrt(mean_square_[c]));
  }
  // The reduction (1 - gain) falls back the way the peak does.
  const float recovered = 1.0F - (1.0F - reading_.limiter_gain) * fall;
  reading_.limiter_gain = std::clamp(std::min(limiter_gain, recovered), 0.0F, 1.0F);
  reading_.compressor_gain = std::clamp(compressor_gain, 0.0F, 1.0F);
}

void Meter::scope(ScopeBlock& out) const noexcept {
  const std::size_t tail = kScopeFrames - ring_pos_;
  std::copy_n(ring_.begin() + static_cast<std::ptrdiff_t>(ring_pos_), tail, out.mono.begin());
  std::copy_n(ring_.begin(), ring_pos_, out.mono.begin() + static_cast<std::ptrdiff_t>(tail));
}

float to_dbfs(float linear, float floor_db) noexcept {
  if (!(linear > 0.0F)) return floor_db;
  return std::max(floor_db, 20.0F * std::log10(linear));
}

}  // namespace huysync::dsp
