#include "huysync/sync/delay_locked_loop.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace huysync::sync {

DelayLockedLoop::DelayLockedLoop(SampleRate nominal, DllConfig config) noexcept
    : config_(config),
      nominal_period_s_(1.0 / std::max(1.0, nominal.as_double())),
      period_s_(nominal_period_s_),
      lock_duration_s_(config.lock_duration_s) {}

void DelayLockedLoop::reset() noexcept {
  rate_trusted_ = rate_trusted_ || locked();
  initialised_ = false;
  elapsed_s_ = 0.0;
  // A rate estimate far from nominal is more likely wrong than right after a restart.
  if (std::abs(period_s_ / nominal_period_s_ - 1.0) > 0.01) {
    period_s_ = nominal_period_s_;
    rate_trusted_ = false;
  }
  lock_duration_s_ = rate_trusted_ ? config_.relock_duration_s : config_.lock_duration_s;
}

bool DelayLockedLoop::update(std::int64_t frames, TimePoint t) noexcept {
  if (!initialised_) {
    origin_ = t;
    ref_time_s_ = 0.0;
    ref_frame_ = frames;
    elapsed_s_ = 0.0;
    initialised_ = true;
    return true;
  }
  const std::int64_t dn = frames - ref_frame_;
  if (dn == 0) return true;  // no progress: nothing to learn
  const double now_s = to_seconds(t - origin_);
  const double predicted = ref_time_s_ + static_cast<double>(dn) * period_s_;
  const double err = now_s - predicted;
  if (dn < 0 || std::abs(err) > config_.max_error_s) {
    reset();
    update(frames, t);
    return false;
  }
  const double interval = static_cast<double>(dn) * period_s_;
  const double bw = elapsed_s_ < lock_duration_s_ ? config_.lock_bandwidth_hz : config_.bandwidth_hz;
  // omega above ~1 would make the loop unstable for very long gaps between updates.
  const double omega = std::min(2.0 * std::numbers::pi * bw * interval, 0.9);
  const double b = std::numbers::sqrt2 * omega;
  const double c = omega * omega;
  ref_time_s_ = predicted + b * err;
  period_s_ += c * err / static_cast<double>(dn);
  ref_frame_ = frames;
  elapsed_s_ += interval;
  // Re-base the origin now and then so the doubles stay small.
  if (ref_time_s_ > 1000.0) {
    origin_ += from_seconds(ref_time_s_);
    ref_time_s_ = 0.0;
  }
  return true;
}

TimePoint DelayLockedLoop::time_of_frame(double frame) const noexcept {
  const double s = ref_time_s_ + (frame - static_cast<double>(ref_frame_)) * period_s_;
  return origin_ + from_seconds(s);
}

TimePoint DelayLockedLoop::reference_time() const noexcept { return origin_ + from_seconds(ref_time_s_); }

}  // namespace huysync::sync
