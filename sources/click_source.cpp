#include "click_source.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace huysync::sources {
namespace {
constexpr double kRate = 48000.0;
constexpr double kPitchHz = 1500.0;
constexpr double kDecayFrames = 0.004 * kRate;  // falls to 1/e in 4 ms
constexpr std::int64_t kTickFrames = 48 * 30;   // silent after 30 ms
}  // namespace

ClickSource::ClickSource(Duration period, float amplitude)
    : period_frames_(std::max<std::int64_t>(
          kTickFrames, static_cast<std::int64_t>(std::llround(to_ms(period) * kRate / 1000.0)))),
      amplitude_(amplitude) {
  info_.name = "click";
  info_.format = timeline::AudioFormat{kInternalRate, 2, timeline::SampleFormat::kF32};
  info_.clock = source::SourceClock::kPulled;
}

Result<source::SourceRead> ClickSource::read(std::span<std::byte> dst, Duration) {
  const std::size_t frames = dst.size() / 8;
  for (std::size_t i = 0; i < frames; ++i) {
    float v = 0.0F;
    if (position_ < kTickFrames) {
      const auto n = static_cast<double>(position_);
      v = static_cast<float>(amplitude_ * std::exp(-n / kDecayFrames) *
                             std::sin(2.0 * std::numbers::pi * kPitchHz * n / kRate));
    }
    position_ = position_ + 1 == period_frames_ ? 0 : position_ + 1;
    std::memcpy(dst.data() + 8 * i, &v, 4);
    std::memcpy(dst.data() + 8 * i + 4, &v, 4);
  }
  return source::SourceRead{frames * 8, false};
}

}  // namespace huysync::sources
