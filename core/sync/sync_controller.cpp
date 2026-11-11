#include "huysync/sync/sync_controller.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "huysync/sync/timing_model.hpp"

namespace huysync::sync {

ControlDecision SyncController::update(Duration error, Duration dt, bool underrun) noexcept {
  ControlDecision d;
  const Duration mag = error < Duration{0} ? -error : error;
  const double e = to_seconds(error);
  if (underrun || mag > config_.resync_threshold) {
    d.band = ControlBand::kResync;
    d.seek_frames = frames_for_error(error);
    d.trim = integral_;
    return d;
  }
  if (mag < config_.hold_threshold) {
    integral_ *= std::exp(-to_seconds(dt) / config_.hold_leak_tau_s);
    d.band = ControlBand::kHold;
    d.trim = integral_;
    return d;
  }
  const bool catchup = mag > config_.catchup_threshold;
  const double limit = catchup ? config_.catchup_limit : config_.normal_limit;
  const double proposed = config_.kp * e + integral_;
  d.trim = std::clamp(proposed, -limit, limit);
  // Integrate only while unsaturated and close to target: no wind-up during catch-up.
  if (!catchup && d.trim == proposed) {
    integral_ = std::clamp(integral_ + config_.ki * e * to_seconds(dt), -config_.integral_limit,
                           config_.integral_limit);
  }
  d.band = catchup ? ControlBand::kCatchUp : ControlBand::kTrim;
  return d;
}

double SyncController::bandwidth_hz() const noexcept { return config_.kp / (2.0 * std::numbers::pi); }

}  // namespace huysync::sync
