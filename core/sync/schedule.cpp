#include "huysync/sync/schedule.hpp"

#include <algorithm>
#include <string>

namespace huysync::sync {

std::string_view to_string(LatencyMode m) noexcept {
  switch (m) {
    case LatencyMode::kLow:
      return "low";
    case LatencyMode::kBalanced:
      return "balanced";
    case LatencyMode::kSafe:
      return "safe";
    case LatencyMode::kCustom:
      return "custom";
  }
  return "balanced";
}

std::optional<LatencyMode> latency_mode_from_string(std::string_view s) noexcept {
  for (auto m : {LatencyMode::kLow, LatencyMode::kBalanced, LatencyMode::kSafe, LatencyMode::kCustom}) {
    if (to_string(m) == s) return m;
  }
  return std::nullopt;
}

LatencyPolicy policy_for(LatencyMode mode) noexcept {
  using std::chrono::milliseconds;
  switch (mode) {
    case LatencyMode::kLow:
      return {milliseconds(20), milliseconds(20), milliseconds(80)};
    case LatencyMode::kSafe:
      return {milliseconds(80), milliseconds(120), milliseconds(200)};
    case LatencyMode::kBalanced:
    case LatencyMode::kCustom:
      break;
  }
  return {milliseconds(40), milliseconds(50), milliseconds(120)};
}

Duration buffer_target_for(LatencyMode mode, bool bluetooth) noexcept {
  const LatencyPolicy p = policy_for(mode);
  return bluetooth ? p.deep_buffer_target : p.buffer_target;
}

Result<Duration> group_latency(std::span<const Duration> downstream, LatencyMode mode,
                               std::optional<Duration> custom) {
  Duration max_l{0};
  for (Duration l : downstream) {
    if (l < Duration{0} || l > kMaxDownstreamLatency) {
      return Error{ErrorCode::kOutOfRange, "downstream latency outside 0..2000 ms"};
    }
    max_l = std::max(max_l, l);
  }
  if (mode == LatencyMode::kCustom) {
    if (!custom) return Error{ErrorCode::kInvalidArgument, "custom latency mode needs a value"};
    const LatencyPolicy low = policy_for(LatencyMode::kLow);
    const Duration minimum = max_l + low.buffer_target + low.headroom;
    if (*custom < minimum) {
      return Error{ErrorCode::kOutOfRange,
                   "custom latency below the minimum of " + std::to_string(to_ms(minimum)) + " ms"};
    }
    if (*custom > kMaxGroupLatency) return Error{ErrorCode::kOutOfRange, "custom latency above 2500 ms"};
    return *custom;
  }
  const LatencyPolicy p = policy_for(mode);
  return max_l + p.buffer_target + p.headroom;
}

TimePoint Schedule::sound_time(double pos) const noexcept {
  return origin_ + from_seconds(pos / rate_.as_double()) + group_latency_;
}

double Schedule::sounding_position(TimePoint t) const noexcept {
  return to_seconds(t - origin_ - group_latency_) * rate_.as_double();
}

double Schedule::ingest_position(TimePoint t) const noexcept {
  return to_seconds(t - origin_) * rate_.as_double();
}

}  // namespace huysync::sync
