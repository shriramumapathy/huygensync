#include "tv_follower.hpp"

#include <cmath>

namespace huysync::api {

void TvFollower::report(const TvPosition& p) {
  if (!p.playing) {
    // Paused or buffering: the TV's clock stands still; place it afresh once it moves again.
    fix_.reset();
    last_ = p;
    return;
  }
  if (p.resolution_s <= 0.01) {
    fix_ = std::make_pair(p.at, p.media_s);  // a fine report is the TV's time as it is
  } else if (last_ && last_->playing && p.media_s > last_->media_s && p.media_s - last_->media_s <= 1.5 &&
             p.at > last_->at) {
    // The second ticked over between the two reports: place the tick in the middle of that gap.
    const TimePoint tick = last_->at + (p.at - last_->at) / 2;
    fix_ = std::make_pair(tick, std::floor(p.media_s + 1e-9));
  } else if (!fix_ || (last_ && std::abs(p.media_s - last_->media_s) > 1.5)) {
    // The first report, or a jump (a seek on the TV): rough until the next tick, half a second in.
    fix_ = std::make_pair(p.at, p.media_s + 0.5 * p.resolution_s);
  }
  last_ = p;
}

std::optional<double> TvFollower::tv_media_at(TimePoint t, double picture_delay_s) const {
  if (!fix_) return std::nullopt;
  return fix_->second + to_seconds(t - fix_->first) - picture_delay_s;
}

std::optional<double> TvFollower::correction(TimePoint t, double heard_s, double picture_delay_s,
                                             Duration lead) {
  const auto tv = tv_media_at(t, picture_delay_s);
  if (!tv) return std::nullopt;
  const double off = *tv - heard_s;
  if (std::abs(off) <= config_.threshold_s) {
    off_count_ = 0;
    return std::nullopt;
  }
  if (++off_count_ < 2) return std::nullopt;
  if (last_seek_ && t - *last_seek_ < config_.min_gap) return std::nullopt;
  off_count_ = 0;
  last_seek_ = t;
  return *tv_media_at(t + lead, picture_delay_s);
}

void TvFollower::reset() {
  fix_.reset();
  last_.reset();
  off_count_ = 0;
  last_seek_.reset();
}

}  // namespace huysync::api
