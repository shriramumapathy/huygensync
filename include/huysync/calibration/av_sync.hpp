// AV sync: how far the sound is from the picture, from a phone that films a screen and records the room
// (P24). The screen flashes white with a click every period; the phone hands over the brightness of each
// camera frame and the loudness of what it heard, both on its own clock.
//   - flash_rises: each flash is found where the brightness crosses halfway between dark and lit, then
//     timed by its shape: however long the camera exposes each frame, the lit block it films keeps its
//     centre and its area, so the flash began at the centroid less half the area (in time). This finds the
//     start finer than a frame and without knowing the exposure.
//   - click_onsets: where the loudness envelope crosses halfway between its floor and the clicks' peaks.
//   - av_offset: each flash paired with the click nearest it (within half a period); the mean of the middle
//     half of the differences, the spread between the 25th and 75th percentiles, rejected with fewer than
//     `min_events` pairs or a wider spread than `max_spread_ms`. Positive: the sound comes late.
// The flashes are not evenly spaced (flash_schedule): a camera filming an even beat sees each flash at
// the same point of its frame, and its error would never average out; spread across the frame, the median
// cancels it.
// Thread-safety: pure functions. Not real-time safe (allocates).
#pragma once

#include <span>
#include <string>
#include <vector>

namespace huysync::calibration {

struct VideoSample {
  double t_ms = 0.0;  // when the frame was captured
  double luma = 0.0;  // its average brightness, any scale
};

struct AvConfig {
  double period_s = 1.5;
  int min_events = 10;
  double max_spread_ms = 15.0;
  double min_contrast = 0.2;  // (lit - dark) / lit, below which nothing flashed
};

// When flash k comes, in ms from the first: about every period, each a different 0-99 ms later.
double flash_schedule(int k, const AvConfig& config = {});

std::vector<double> flash_rises(std::span<const VideoSample> frames, const AvConfig& config = {});
std::vector<double> click_onsets(double t0_ms, double step_ms, std::span<const float> envelope,
                                 const AvConfig& config = {});

struct AvResult {
  bool ok = false;
  double offset_ms = 0.0;
  double spread_ms = 0.0;
  int events = 0;
  double fps = 0.0;  // the camera's, as filmed
  std::string reason;
};

AvResult av_offset(std::span<const double> flashes_ms, std::span<const double> clicks_ms,
                   const AvConfig& config = {});

}  // namespace huysync::calibration
