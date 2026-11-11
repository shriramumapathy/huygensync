#include "huysync/sync/ingest_rate_controller.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::sync {

double IngestRateController::update(Duration fill, Duration dt) noexcept {
  const double x = to_seconds(fill);
  const double h = std::max(0.0, to_seconds(dt));
  if (!primed_) {
    filtered_s_ = x;
    primed_ = true;
  } else {
    const double a = 1.0 - std::exp(-h / config_.filter_tau_s);
    filtered_s_ += a * (x - filtered_s_);
  }
  const double e = filtered_s_ - to_seconds(config_.target_fill);
  integral_ = std::clamp(integral_ + config_.ki * e * h, -config_.limit, config_.limit);
  const double wanted = std::clamp(config_.kp * e + integral_, -config_.limit, config_.limit);
  const double max_step = config_.slew_per_s * h;
  trim_ += std::clamp(wanted - trim_, -max_step, max_step);
  return trim_;
}

void IngestRateController::reset() noexcept {
  primed_ = false;
  filtered_s_ = 0.0;
  integral_ = 0.0;
  trim_ = 0.0;
}

}  // namespace huysync::sync
