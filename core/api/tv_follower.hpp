// TvFollower: keeps the sound with a TV's picture. The TV plays the video by its own clock; HuygenSync
// plays the sound and can move it (a re-seek). The follower turns the TV's position reports into an
// estimate of the media time on the TV's screen at any moment, and asks for a re-seek of the sound only
// when it is off by more than a threshold in two reports running, and not more than once in 5 s.
//
// A coarse report (DLNA's whole seconds) is placed by timing the moment the reported second ticks over:
// between the last report that said n and the first that said n+1 the TV passed n+1 exactly, so polled
// every 0.1 s the TV's clock is known to about ±0.05 s. A fine report (Cast) is used as it is.
// Thread-safety: a value type, used on the control thread. Pure: no clock of its own.
#pragma once

#include <optional>

#include "huysync/api/watch.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

class TvFollower {
 public:
  struct Config {
    double threshold_s = 0.15;  // re-seek past this (DLNA); Cast uses 0.12
    Duration min_gap = std::chrono::seconds(5);
  };
  TvFollower() = default;
  explicit TvFollower(Config c) : config_(c) {}

  // A position report from the TV.
  void report(const TvPosition& p);
  // The TV's media time on screen at `t` (its report less the picture delay), once it is known.
  [[nodiscard]] std::optional<double> tv_media_at(TimePoint t, double picture_delay_s) const;
  // Given the sound's media time heard at `t`, where the sound should be re-seeked to (to be heard from
  // `t + lead`), or nothing when it is close enough.
  std::optional<double> correction(TimePoint t, double heard_s, double picture_delay_s, Duration lead);
  void reset();

 private:
  Config config_{};
  // The TV's media time at a reference moment, once placed.
  std::optional<std::pair<TimePoint, double>> fix_;
  std::optional<TvPosition> last_;
  int off_count_ = 0;
  std::optional<TimePoint> last_seek_;
};

}  // namespace huysync::api
