// IngestRateController: absorbs the mismatch between a live source's clock and the host clock, once, at
// ingest. Input is the fill of the ingest buffer (frames written to the timeline ahead of the schedule's
// ingest position); output is a trim of the ingest resampler's ratio. Fill is low-pass filtered first,
// because network and capture sources deliver in bursts.
// Positive trim: consume source frames faster (the source is running fast).
// Thread-safety: not thread-safe; owned by the ingest thread. Real-time safe.
#pragma once

#include "huysync/util/types.hpp"

namespace huysync::sync {

struct IngestControllerConfig {
  Duration target_fill = std::chrono::milliseconds(60);
  double filter_tau_s = 2.0;
  double kp = 0.1;             // 1/s
  double ki = 0.005;           // 1/s^2
  double limit = 0.003;        // +/-3000 ppm: more than any real clock error
  double slew_per_s = 0.0002;  // the trim changes by at most 200 ppm per second: no audible jumps
};

class IngestRateController {
 public:
  explicit IngestRateController(IngestControllerConfig config = {}) noexcept : config_(config) {}

  // HUYSYNC_RT
  double update(Duration fill, Duration dt) noexcept;
  void reset() noexcept;
  [[nodiscard]] double trim() const noexcept { return trim_; }
  [[nodiscard]] Duration filtered_fill() const noexcept { return from_seconds(filtered_s_); }
  [[nodiscard]] const IngestControllerConfig& config() const noexcept { return config_; }

 private:
  IngestControllerConfig config_;
  bool primed_ = false;
  double filtered_s_ = 0.0;
  double integral_ = 0.0;
  double trim_ = 0.0;
};

}  // namespace huysync::sync
