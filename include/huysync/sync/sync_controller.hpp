// SyncController: per-output policy that turns a sync error into a resample-ratio trim or a hard resync.
//   |error| < hold          : hold; the ratio returns to the measured device rate (the integral term leaks
//                             away, so a bias learnt during start-up cannot push the error to the band edge)
//   hold .. resync          : PI trim, limited to the normal authority (+/-0.1 %) near the target and to
//                             the catch-up authority (+/-0.5 %) beyond `catchup_threshold`
//   |error| > resync, or an underrun: one hard resync by the exact number of frames, no hunting
// The measured error responds immediately to a trim (it is computed for the next frame to be written), so
// the plant is a pure integrator: d(error)/dt = -trim.
// Thread-safety: not thread-safe; one instance per output, used by the sync thread. Real-time safe.
#pragma once

#include <optional>

#include "huysync/util/types.hpp"

namespace huysync::sync {

struct ControllerConfig {
  Duration hold_threshold = std::chrono::microseconds(500);
  Duration catchup_threshold = std::chrono::milliseconds(2);
  Duration resync_threshold = std::chrono::milliseconds(40);
  double kp = 1.0;               // 1/s: trim per second of error
  double ki = 0.05;              // 1/s^2
  double normal_limit = 0.001;   // +/-0.1 %
  double catchup_limit = 0.005;  // +/-0.5 %
  double integral_limit = 0.0005;
  double hold_leak_tau_s = 10.0;
};

enum class ControlBand { kHold, kTrim, kCatchUp, kResync };

struct ControlDecision {
  ControlBand band = ControlBand::kHold;
  double trim = 0.0;                  // relative ratio change; positive consumes the timeline faster
  std::optional<double> seek_frames;  // set only for kResync: timeline frames to jump forward
};

class SyncController {
 public:
  explicit SyncController(ControllerConfig config = {}) noexcept : config_(config) {}

  // `dt` is the time since the previous update. HUYSYNC_RT
  ControlDecision update(Duration error, Duration dt, bool underrun) noexcept;
  void reset() noexcept { integral_ = 0.0; }
  [[nodiscard]] double integral() const noexcept { return integral_; }
  [[nodiscard]] const ControllerConfig& config() const noexcept { return config_; }

  // Closed-loop bandwidth of the proportional path, in Hz (for matching against the estimator).
  [[nodiscard]] double bandwidth_hz() const noexcept;

 private:
  ControllerConfig config_;
  double integral_ = 0.0;
};

}  // namespace huysync::sync
