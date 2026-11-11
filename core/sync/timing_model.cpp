#include "huysync/sync/timing_model.hpp"

namespace huysync::sync {

TimePoint predicted_sound_time(const OutputTiming& t, Duration downstream_latency) noexcept {
  const double ahead_s = static_cast<double>(t.frames_written - t.ref_frame) * t.seconds_per_frame;
  return TimePoint{Duration{t.ref_time_ns}} + from_seconds(ahead_s) + downstream_latency;
}

Duration sync_error(const OutputTiming& t, Duration downstream_latency, const Schedule& schedule) noexcept {
  return predicted_sound_time(t, downstream_latency) - schedule.sound_time(t.next_position);
}

double frames_for_error(Duration error, SampleRate rate) noexcept {
  return to_seconds(error) * rate.as_double();
}

}  // namespace huysync::sync
