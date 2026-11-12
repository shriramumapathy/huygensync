// DelayLockedLoop: turns jittery (frames consumed, host time) observations from a device into a smooth
// mapping between the device's frame count and host time, and so into the device's true rate.
// This is the second-order loop from Adriaensen, "Using a DLL to filter time", generalised to a variable
// number of frames per update. A wider bandwidth is used for the first seconds to lock, then a narrow one
// for jitter rejection.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe: update() and queries do no
// allocation, locking or I/O.
#pragma once

#include <cstdint>

#include "huysync/util/types.hpp"

namespace huysync::sync {

struct DllConfig {
  double bandwidth_hz = 0.1;  // steady-state loop bandwidth
  // A wider loop at start converges faster but turns timestamp jitter into rate noise of thousands of ppm
  // if it is too wide; 0.5 Hz for 2 s keeps the rate error at handover in the tens of ppm.
  double lock_bandwidth_hz = 0.5;
  double lock_duration_s = 2.0;
  // After reset() with a trusted rate estimate (a reconnect or underrun), the loop only has to re-learn
  // its phase, which takes much less time.
  double relock_duration_s = 0.5;
  double max_error_s = 0.25;  // an observation further off than this is a discontinuity: re-lock
};

class DelayLockedLoop {
 public:
  explicit DelayLockedLoop(SampleRate nominal, DllConfig config = {}) noexcept;

  // Forget everything except the current period estimate (used after a device restart).
  void reset() noexcept;
  // The device had consumed `frames` frames in total at host time `t`. HUYSYNC_RT
  // Returns false if the observation was treated as a discontinuity and the loop re-locked.
  bool update(std::int64_t frames, TimePoint t) noexcept;

  [[nodiscard]] bool initialised() const noexcept { return initialised_; }
  [[nodiscard]] bool locked() const noexcept { return initialised_ && elapsed_s_ >= lock_duration_s_; }
  // Seconds per device frame, smoothed.
  [[nodiscard]] double seconds_per_frame() const noexcept { return period_s_; }
  [[nodiscard]] double rate_hz() const noexcept { return 1.0 / period_s_; }
  // Predicted host time at which the device consumes (releases) frame index `frame`. HUYSYNC_RT
  [[nodiscard]] TimePoint time_of_frame(double frame) const noexcept;
  [[nodiscard]] std::int64_t reference_frame() const noexcept { return ref_frame_; }
  [[nodiscard]] TimePoint reference_time() const noexcept;
  [[nodiscard]] const DllConfig& config() const noexcept { return config_; }

 private:
  DllConfig config_;
  double nominal_period_s_;
  double period_s_;
  bool initialised_ = false;
  TimePoint origin_{};       // host time origin; times below are seconds after it (keeps precision)
  double ref_time_s_ = 0.0;  // filtered time of ref_frame_
  std::int64_t ref_frame_ = 0;
  double elapsed_s_ = 0.0;
  double lock_duration_s_ = 0.0;
  bool rate_trusted_ = false;  // the period estimate has been through a full lock
};

}  // namespace huysync::sync
