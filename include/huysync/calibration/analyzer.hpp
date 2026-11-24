// Analyzer: finds when a known sweep arrives in a recording, and decides whether to trust it.
//   - Generalised cross-correlation whitened by the reference spectrum inside the sweep band (sweep
//     deconvolution): peaks as sharp as PHAT's, so reflections are separable, while the paths keep their
//     true relative levels (plain PHAT on the cross-spectrum distorts them; see analyzer.cpp).
//   - Peak picked on the envelope of the analytic signal (negative frequencies zeroed before the inverse
//     FFT), never on the rectified raw correlation, which oscillates at the carrier (finding 25).
//   - The earliest peak within 10 dB of the maximum wins, not the strongest: a reflection can be louder
//     than the direct path (finding 26).
//   - A peak-to-floor ratio gates each detection; a clipped window is rejected outright.
//   - The recording at the detected arrival must look like the sweep (normalised correlation at that lag):
//     a programme transient (a drum hit, a step) can whiten into a sharp peak but does not resemble a sweep.
//   - combine(): three repeats, median, rejected if the spread exceeds 2 ms. A rejected result changes
//     nothing downstream.
// Thread-safety: pure functions. Not real-time safe (allocates).
#pragma once

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace huysync::calibration {

struct AnalyzerConfig {
  double band_low_hz = 400.0;
  double band_high_hz = 8000.0;
  double min_peak_to_floor_db = 20.0;
  double earliest_within_db = 10.0;
  double min_match = 0.2;  // normalised correlation with the sweep at the detected arrival
  float clip_level = 0.999F;
  double max_clipped_fraction = 0.0005;
};

struct Detection {
  bool ok = false;
  // Start of the reference, seconds after the start of the recording; also set when the arrival was found
  // but rejected for not looking like the sweep, so a report can say where it was.
  double arrival_s = 0.0;
  double peak_to_floor_db = 0.0;
  double match = 0.0;  // normalised correlation with the reference at the arrival
  std::string reason;  // why it was rejected
};

// Searches `recording` (mono, `rate`) for `reference` starting within [window_start_s, window_start_s +
// window_len_s].
Detection detect(std::span<const float> recording, double rate, double window_start_s, double window_len_s,
                 std::span<const float> reference, const AnalyzerConfig& config = {});

struct Combined {
  bool ok = false;
  double value_s = 0.0;   // median
  double spread_s = 0.0;  // max - min of the valid repeats
  int valid = 0;
  std::string reason;
};

Combined combine(std::span<const Detection> repeats, double max_spread_s = 0.002, int min_valid = 3);

}  // namespace huysync::calibration
