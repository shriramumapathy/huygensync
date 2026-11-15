// Meter: what one output is playing, measured after the limiter: peak and RMS per channel, how far the
// limiter is turning the signal down, and the most recent frames for a spectrum.
// Contract: peak rises at once and falls 20 dB per 1.7 s; RMS is a 300 ms exponential average; a full-scale
// sine reads 0 dBFS peak and -3.01 dBFS RMS. limiter_gain is the smallest gain the limiter applied lately
// (1: untouched), recovering at the peak's rate.
// Thread-safety: not thread-safe; owned by one output thread, which publishes reading() and scope()
// through seqlocks. Real-time safe: process, reading, scope. No allocation.
#pragma once

#include <array>
#include <cstddef>
#include <span>

namespace huysync::dsp {

struct MeterReading {
  std::array<float, 2> peak{};   // linear, left and right
  std::array<float, 2> rms{};    // linear
  float limiter_gain = 1.0F;     // linear, 0..1
  float compressor_gain = 1.0F;  // linear, 0..1: the compressor's reduction (makeup not counted)
};

inline constexpr std::size_t kScopeFrames = 2048;

// The last kScopeFrames frames, (left + right) / 2, oldest first. Trivially copyable: it travels through a
// SeqLock.
struct ScopeBlock {
  std::array<float, kScopeFrames> mono{};
};

class Meter {
 public:
  explicit Meter(double rate = 48000.0) noexcept;
  // `limiter_gain`: the smallest gain the limiter applied inside this block; `compressor_gain` the
  // compressor's (already smoothed by its release, so it is shown as it is). HUYSYNC_RT
  void process(std::span<const float> stereo, float limiter_gain, float compressor_gain = 1.0F) noexcept;
  [[nodiscard]] const MeterReading& reading() const noexcept { return reading_; }
  void scope(ScopeBlock& out) const noexcept;  // HUYSYNC_RT

 private:
  double rate_;
  MeterReading reading_{};
  std::array<double, 2> mean_square_{};
  std::array<float, kScopeFrames> ring_{};
  std::size_t ring_pos_ = 0;
};

// 20 * log10(linear), with silence reported as `floor_db`.
float to_dbfs(float linear, float floor_db = -120.0F) noexcept;

}  // namespace huysync::dsp
