#include "tone_source.hpp"

#include <cmath>
#include <cstring>
#include <numbers>

namespace huysync::sources {

ToneSource::ToneSource(double frequency_hz, float amplitude)
    : frequency_(frequency_hz), amplitude_(amplitude) {
  info_.name = amplitude == 0.0F ? "silence" : "tone";
  info_.format = timeline::AudioFormat{kInternalRate, 2, timeline::SampleFormat::kF32};
  info_.clock = source::SourceClock::kPulled;
}

Result<source::SourceRead> ToneSource::read(std::span<std::byte> dst, Duration) {
  const std::size_t frames = dst.size() / 8;
  const double step = 2.0 * std::numbers::pi * frequency_ / 48000.0;
  for (std::size_t i = 0; i < frames; ++i) {
    const auto v = static_cast<float>(amplitude_ * std::sin(phase_));
    phase_ = std::fmod(phase_ + step, 2.0 * std::numbers::pi);
    std::memcpy(dst.data() + 8 * i, &v, 4);
    std::memcpy(dst.data() + 8 * i + 4, &v, 4);
  }
  return source::SourceRead{frames * 8, false};
}

}  // namespace huysync::sources
