// Compressor: a stereo-linked, feed-forward dynamic range compressor with a soft knee. Night mode is one
// setting of it: quiet passages come up, loud ones go down, so speech stays clear at a low volume.
// Contract: the static curve (output level against a steady input level, peak dBFS) is exactly
// static_curve_db(); attack and release only decide how fast the gain gets there. A disabled compressor
// passes the signal bit-exact. Settings are a fixed-size value; a change takes effect from the next block
// and is smoothed by the same attack and release.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe: set, process.
#pragma once

#include <span>

#include "huysync/util/result.hpp"

namespace huysync::dsp {

struct CompressorSettings {
  bool enabled = false;
  float threshold_db = -24.0F;  // where compression starts (middle of the knee), dBFS peak
  float ratio = 3.0F;           // input dB above the threshold per output dB, 1..20
  float knee_db = 6.0F;         // width of the soft knee, 0..24
  float attack_ms = 10.0F;      // 0.1..200
  float release_ms = 200.0F;    // 5..3000
  float makeup_db = 0.0F;       // added after compression, 0..24
  bool operator==(const CompressorSettings&) const noexcept = default;
};

// Night mode: a low threshold, a high ratio and makeup gain.
CompressorSettings night_mode() noexcept;
Status validate(const CompressorSettings& s);

// Output level for a steady input level, both dBFS (makeup included).
double static_curve_db(const CompressorSettings& s, double input_db) noexcept;

class Compressor {
 public:
  explicit Compressor(double rate = 48000.0) noexcept;
  void set(const CompressorSettings& s) noexcept;  // HUYSYNC_RT
  // Returns the smallest gain it applied in this block (linear, makeup excluded); 1 when disabled.
  float process(std::span<float> stereo) noexcept;  // HUYSYNC_RT
  void reset() noexcept;
  [[nodiscard]] const CompressorSettings& settings() const noexcept { return s_; }

 private:
  double rate_;
  CompressorSettings s_{};
  double attack_coef_ = 0.0;
  double release_coef_ = 0.0;
  double detector_release_ = 0.0;
  double envelope_ = 0.0;      // linear peak envelope of the input
  double reduction_db_ = 0.0;  // smoothed gain reduction, <= 0
  double makeup_ = 1.0;
};

}  // namespace huysync::dsp
