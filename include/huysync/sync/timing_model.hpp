// OutputTimingModel: when will the next frame an output writes become sound?
//   t_sound = t_dev(next device frame) + L_d
// where t_dev comes from the output's delay-locked loop (host-side measured position, which accounts for
// the frames queued on the host) and L_d is the downstream latency estimate.
// The sync error is t_sound minus the scheduled time of the timeline position that frame carries; positive
// means the output is late.
// Thread-safety: value types and pure functions. Real-time safe.
#pragma once

#include <cstdint>

#include "huysync/sync/schedule.hpp"
#include "huysync/util/types.hpp"

namespace huysync::sync {

// What an output publishes after each write (trivially copyable: it travels through a SeqLock).
struct OutputTiming {
  bool valid = false;
  bool locked = false;              // the DLL has finished its lock period
  std::int64_t ref_frame = 0;       // DLL reference: device frame index ...
  std::int64_t ref_time_ns = 0;     // ... consumed at this host time
  double seconds_per_frame = 0.0;   // DLL period estimate
  std::int64_t frames_written = 0;  // device frames written so far = index of the next device frame
  double next_position = 0.0;       // timeline position carried by that next device frame
  std::int64_t queued = 0;          // device frames queued at the last measurement
  std::uint64_t xruns = 0;
  std::uint64_t seek_ack = 0;       // last seek command the output applied
  std::uint64_t probe_done = 0;     // last calibration probe the output finished playing
  std::int64_t measured_at_ns = 0;  // host time of the measurement
};

TimePoint predicted_sound_time(const OutputTiming& t, Duration downstream_latency) noexcept;

// Positive: the output is late.
Duration sync_error(const OutputTiming& t, Duration downstream_latency, const Schedule& schedule) noexcept;

// Timeline frames the output must jump forward (negative: back) to remove `error`.
double frames_for_error(Duration error, SampleRate rate = kInternalRate) noexcept;

}  // namespace huysync::sync
