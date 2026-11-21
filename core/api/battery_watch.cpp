#include "huysync/api/battery_watch.hpp"

namespace huysync::api {

Status validate(const BatteryThresholds& t) {
  if (!(t.leave >= 0 && t.leave < t.low && t.low < t.warn && t.warn <= 100)) {
    return Error{ErrorCode::kOutOfRange, "battery thresholds must be 0 <= leave < low < warn <= 100"};
  }
  if (!(t.rejoin > t.leave && t.rejoin <= 100)) {
    return Error{ErrorCode::kOutOfRange, "battery rejoin must be above leave and at most 100"};
  }
  return ok_status();
}

std::string_view to_string(BatteryLevel l) noexcept {
  switch (l) {
    case BatteryLevel::kOk:
      return "ok";
    case BatteryLevel::kWarn:
      return "warn";
    case BatteryLevel::kLow:
      return "low";
    case BatteryLevel::kLeave:
      return "leave";
  }
  return "ok";
}

std::string_view to_string(BatteryChange c) noexcept {
  switch (c) {
    case BatteryChange::kNone:
      return "none";
    case BatteryChange::kWarn:
      return "warn";
    case BatteryChange::kLow:
      return "low";
    case BatteryChange::kLeave:
      return "leave";
    case BatteryChange::kCharged:
      return "charged";
  }
  return "none";
}

BatteryChange BatteryWatch::update(const DeviceId& id, int percent, TimePoint now) {
  if (percent < 0 || percent > 100) return BatteryChange::kNone;  // not a reading: ignored
  const auto [it, fresh] = devices_.try_emplace(id);
  State& s = it->second;
  if (fresh || percent > s.percent) {
    // First reading, or charging: a new discharge starts here.
    s.run_start = now;
    s.run_start_percent = percent;
  }
  if (fresh || percent != s.percent) s.last_change = now;
  s.percent = percent;

  // Where the reading puts it, with hysteresis on the way back up.
  const auto below = [&](int threshold) { return threshold > 0 && percent <= threshold; };
  const auto above = [&](int threshold) { return percent >= threshold + kHysteresis; };
  BatteryLevel next = s.level;
  if (below(t_.leave)) {
    next = BatteryLevel::kLeave;
  } else if (below(t_.low)) {
    if (s.level < BatteryLevel::kLow || (s.level == BatteryLevel::kLeave && above(t_.leave)))
      next = BatteryLevel::kLow;
  } else if (below(t_.warn)) {
    if (s.level < BatteryLevel::kWarn || (s.level > BatteryLevel::kWarn && above(t_.low)))
      next = BatteryLevel::kWarn;
  } else if (s.level == BatteryLevel::kOk || above(t_.warn)) {
    next = BatteryLevel::kOk;
  }
  const BatteryLevel was = s.level;
  s.level = next;
  if (next == BatteryLevel::kLeave && was != BatteryLevel::kLeave) {
    s.left = true;
    return BatteryChange::kLeave;
  }
  if (s.left && percent >= t_.rejoin) {
    s.left = false;
    return BatteryChange::kCharged;
  }
  if (next > was) return next == BatteryLevel::kLow ? BatteryChange::kLow : BatteryChange::kWarn;
  return BatteryChange::kNone;
}

BatteryLevel BatteryWatch::level(const DeviceId& id) const {
  const auto it = devices_.find(id);
  return it == devices_.end() ? BatteryLevel::kOk : it->second.level;
}

std::optional<Duration> BatteryWatch::time_left(const DeviceId& id) const {
  const auto it = devices_.find(id);
  if (it == devices_.end()) return std::nullopt;
  const State& s = it->second;
  const int used = s.run_start_percent - s.percent;
  const Duration span = s.last_change - s.run_start;
  if (used <= 0 || span < kMinSpan) return std::nullopt;
  // Percent per second over the discharge so far, applied to what is left.
  const double rate = used / to_seconds(span);
  return std::chrono::duration_cast<Duration>(std::chrono::duration<double>(s.percent / rate));
}

}  // namespace huysync::api
