#include "huysync/api/self_heal.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::api {

std::string_view to_string(HealTrigger t) noexcept {
  switch (t) {
    case HealTrigger::kCodec:
      return "codec changed";
    case HealTrigger::kReconnect:
      return "reconnected";
    case HealTrigger::kUnderruns:
      return "dropouts";
    case HealTrigger::kDelayReport:
      return "its reported delay changed";
  }
  return "?";
}

void SelfHeal::trigger(const DeviceId& id, HealTrigger why, TimePoint now) {
  auto& e = entries_[id];
  const TimePoint at = now + config_.settle;
  // A later trigger moves the check later: the speaker is still changing.
  if (!e.pending || e.pending->first < at) e.pending = std::pair{at, why};
}

void SelfHeal::forget(const DeviceId& id) { entries_.erase(id); }

std::optional<HealDue> SelfHeal::due(TimePoint now, std::span<const DeviceId> members) {
  if (checking_) return std::nullopt;
  std::optional<HealDue> best;
  TimePoint best_at{};
  for (const auto& id : members) {
    auto& e = entries_[id];
    if (!e.seen) e.seen = now;  // a new output is first checked one round-robin period after it joined
    if (e.checked && *e.checked + config_.min_between > now && e.pending && e.pending->first <= now) {
      e.pending->first = *e.checked + config_.min_between;  // checked very recently: wait
    }
    const TimePoint last = e.checked.value_or(*e.seen);
    std::optional<std::pair<TimePoint, std::string>> want;
    if (e.pending && e.pending->first <= now) {
      want = std::pair{e.pending->first, std::string(to_string(e.pending->second))};
    } else if (last + config_.round_robin <= now) {
      want = std::pair{last + config_.round_robin, std::string("round robin")};
    }
    if (want && (!best || want->first < best_at)) {
      best = HealDue{id, want->second};
      best_at = want->first;
    }
  }
  return best;
}

void SelfHeal::started(const DeviceId& id, TimePoint now) {
  auto& e = entries_[id];
  if (!e.seen) e.seen = now;
  e.checked = now;
  e.pending.reset();
  checking_ = true;
}

SelfHeal::Verdict SelfHeal::judge(const Json& row) const {
  if (!row.is_object() || !row.value("ok", false))
    return {std::nullopt, row.value("reason", std::string("not found"))};
  if (row.value("valid_repeats", 0) < 2) return {std::nullopt, "not every sweep was found"};
  if (row.value("spread_ms", 1e9) > config_.max_spread_ms) return {std::nullopt, "the sweeps disagreed"};
  if (row.value("peak_to_floor_db", 0.0) < config_.min_peak_to_floor_db)
    return {std::nullopt, "too close to the noise"};
  const double err = row.value("error_ms", 0.0);
  if (!std::isfinite(err)) return {std::nullopt, "no figure"};
  if (std::abs(err) < config_.min_error_ms) return {std::nullopt, "in time"};
  return {std::clamp(err, -config_.max_step_ms, config_.max_step_ms), "corrected"};
}

}  // namespace huysync::api
