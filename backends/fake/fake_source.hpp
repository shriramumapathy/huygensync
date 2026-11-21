// FakeSource: test tones, impulses, silence or a position ramp, pulled or live with a source clock error,
// delivered in bursts, with scripted stalls and odd-sized reads.
// The ramp encodes each frame's index n as (n mod 65536) / 65536 - 0.5 on both channels. At 48 kHz with a
// pulled clock the index equals the timeline position, which lets tests decode what a device is playing.
// Thread-safety: read() from the ingest thread only.
#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include "huysync/source/audio_source.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::fake {

inline constexpr double kRampPeriod = 65536.0;
// Ramp value for frame index n.
float ramp_value(std::int64_t n) noexcept;
// Inverse of ramp_value, modulo the ramp period.
double ramp_position(float v) noexcept;

struct FakeSourceConfig {
  std::string name = "fake";
  timeline::AudioFormat format{};
  source::SourceClock clock = source::SourceClock::kPulled;
  // kNoise: seeded white noise at `amplitude` peak, standing in for music that masks a quiet sweep.
  enum class Signal { kSine, kRamp, kSilence, kImpulses, kNoise } signal = Signal::kSine;
  double frequency = 440.0;
  float amplitude = 0.5F;
  double ppm = 0.0;                                     // live only: the source's clock error
  Duration burst{0};                                    // live only: deliver in chunks of this much audio
  std::vector<std::pair<TimePoint, TimePoint>> stalls;  // live only: nothing arrives in [first, second)
  std::size_t max_bytes_per_read = 0;        // 0: unlimited; otherwise reads return at most this many bytes
  std::optional<std::int64_t> total_frames;  // end of stream after this many frames
};

class FakeSource final : public source::AudioSource {
 public:
  FakeSource(FakeSourceConfig config, util::Clock& clock);
  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;
  [[nodiscard]] std::int64_t frames_produced() const noexcept { return produced_; }

 private:
  [[nodiscard]] float sample(std::int64_t n) const noexcept;
  [[nodiscard]] std::int64_t available_frames(TimePoint now) const noexcept;

  FakeSourceConfig config_;
  util::Clock& clock_;
  source::SourceInfo info_;
  std::optional<TimePoint> start_;
  std::int64_t produced_ = 0;       // whole frames generated
  std::vector<std::byte> pending_;  // bytes generated but not yet returned
  std::size_t pending_off_ = 0;
  std::vector<float> scratch_;
};

}  // namespace huysync::backends::fake
