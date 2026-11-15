// Loudness: measurement after ITU-R BS.1770 (K-weighting, 400 ms blocks, gating) and normalisation of a
// source towards a target, so one track does not come in much louder than the last.
// LoudnessNormalizer contract: the estimate follows the source's short-term (3 s) loudness with a 3 s
// time constant, and the gain (target minus estimate, within -20..+15 dB) moves smoothly inside each
// 100 ms step. A moment below -70 LUFS, or more than 20 LU under the short-term loudness (silence, a pause,
// a sudden quiet bar), does not move it. A whole track much quieter than the last is followed. Disabled,
// it passes the signal bit-exact.
// Thread-safety: not thread-safe; one thread (ingest). Real-time safe: process. integrated_loudness
// allocates and is for tests and offline use.
#pragma once

#include <array>
#include <span>

#include "huysync/util/result.hpp"

namespace huysync::dsp {

struct LoudnessSettings {
  bool enabled = false;
  float target_lufs = -18.0F;  // -40..-5
  bool operator==(const LoudnessSettings&) const noexcept = default;
};
Status validate(const LoudnessSettings& s);

// The two-stage K-weighting filter of BS.1770 for one channel.
class KWeighting {
 public:
  explicit KWeighting(double rate = 48000.0) noexcept;
  double process(double x) noexcept;
  void reset() noexcept {
    s1_ = {};
    s2_ = {};
  }

 private:
  std::array<double, 5> c1_{};  // b0 b1 b2 a1 a2
  std::array<double, 5> c2_{};
  std::array<double, 2> s1_{};
  std::array<double, 2> s2_{};
};

// Integrated loudness of interleaved stereo, LUFS (absolute and relative gates). -inf for silence.
double integrated_loudness(std::span<const float> stereo, double rate = 48000.0);

class LoudnessNormalizer {
 public:
  static constexpr double kMinGainDb = -20.0;
  static constexpr double kMaxGainDb = 15.0;

  explicit LoudnessNormalizer(double rate = 48000.0) noexcept;
  void set(const LoudnessSettings& s) noexcept;    // HUYSYNC_RT
  void process(std::span<float> stereo) noexcept;  // HUYSYNC_RT
  // The source's loudness as estimated, LUFS (the target before anything was measured), and the gain.
  [[nodiscard]] double estimate_lufs() const noexcept { return estimate_; }
  [[nodiscard]] double gain_db() const noexcept { return gain_db_; }
  [[nodiscard]] const LoudnessSettings& settings() const noexcept { return s_; }

 private:
  void end_of_step() noexcept;

  LoudnessSettings s_{};
  std::array<KWeighting, 2> k_;
  std::size_t step_frames_;  // 100 ms
  std::size_t in_step_ = 0;
  double step_energy_ = 0.0;             // sum of K-weighted squares in this step
  std::array<double, 30> last_steps_{};  // mean squares of the last 30 steps: 3 s, the newest 4 are 400 ms
  std::size_t steps_seen_ = 0;
  double estimate_ = -18.0;
  double gain_db_ = 0.0;
  double gain_ = 1.0;       // linear, applied now
  double gain_step_ = 0.0;  // per frame, towards the new gain
};

}  // namespace huysync::dsp
