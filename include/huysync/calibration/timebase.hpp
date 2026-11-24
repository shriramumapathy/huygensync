// Timebase: where a recording's samples are in host time. A microphone's sample clock is a crystal of its
// own, a few tens of ppm off the nominal rate, and each chunk's measured time jitters; anchoring the whole
// recording to its first chunk at the nominal rate turns both into errors (an offset per run, a drift
// within it). This fits one line through every chunk's measurement instead: the start and the true rate.
// Thread-safety: a free function on values. Not real-time safe (allocates).
#pragma once

#include <span>

namespace huysync::calibration {

struct TimeStamp {
  double frame = 0.0;    // index of the chunk's first frame in the recording
  double seconds = 0.0;  // its measured time, seconds after a fixed host instant
};

struct Timebase {
  bool fitted = false;             // false: too few stamps; the nominal line is returned
  double offset_s = 0.0;           // host time of frame 0, seconds after the same instant
  double seconds_per_frame = 0.0;  // 1 / the microphone's true rate
  double residual_rms_s = 0.0;     // how far the stamps scatter about the line
  [[nodiscard]] double at(double frame) const noexcept { return offset_s + frame * seconds_per_frame; }
  [[nodiscard]] double frame_at(double seconds) const noexcept {
    return (seconds - offset_s) / seconds_per_frame;
  }
};

// Least squares through the stamps, once more without those further than three times the scatter (a
// chunk whose measurement caught a scheduling hiccup). A rate further than `max_ppm` from `nominal_rate`
// is not believed and the nominal one is kept, fitting the offset alone.
Timebase fit_timebase(std::span<const TimeStamp> stamps, double nominal_rate, double max_ppm = 500.0);

}  // namespace huysync::calibration
