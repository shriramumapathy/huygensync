#include "huysync/api/group_sync.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::api {

std::string_view to_string(GroupKind k) noexcept {
  return k == GroupKind::kEarphones ? "earphones" : "speakers";
}

std::optional<GroupKind> group_kind_from_string(std::string_view s) noexcept {
  if (s == "speakers") return GroupKind::kSpeakers;
  if (s == "earphones") return GroupKind::kEarphones;
  return std::nullopt;
}

std::string_view to_string(SyncVerdict v) noexcept {
  switch (v) {
    case SyncVerdict::kIdle:
      return "idle";
    case SyncVerdict::kSettling:
      return "settling";
    case SyncVerdict::kInSync:
      return "in_sync";
    case SyncVerdict::kAcceptable:
      return "acceptable";
    case SyncVerdict::kOutOfSync:
      return "out_of_sync";
  }
  return "unknown";
}

std::string_view to_string(SyncBasis b) noexcept {
  switch (b) {
    case SyncBasis::kAssumed:
      return "assumed";
    case SyncBasis::kReported:
      return "reported";
    case SyncBasis::kMeasured:
      return "measured";
  }
  return "unknown";
}

SyncBasis basis_from_latency_source(std::string_view source) noexcept {
  if (source == "acoustic" || source == "cached") return SyncBasis::kMeasured;
  if (source == "delay_report") return SyncBasis::kReported;
  return SyncBasis::kAssumed;
}

SyncLevel sync_level(const std::vector<MemberSync>& members) noexcept {
  SyncLevel level;
  level.members = members.size();
  double lo = 0.0;
  double hi = 0.0;
  bool finite = true;
  for (const auto& m : members) {
    if (!m.playing) continue;
    finite = finite && std::isfinite(m.sync_error_ms);
    if (level.playing == 0) {
      lo = hi = m.sync_error_ms;
      level.basis = m.basis;
    } else {
      lo = std::min(lo, m.sync_error_ms);
      hi = std::max(hi, m.sync_error_ms);
      level.basis = std::min(level.basis, m.basis);
    }
    ++level.playing;
  }
  if (level.playing == 0) {
    level.verdict = level.members == 0 ? SyncVerdict::kIdle : SyncVerdict::kSettling;
    return level;
  }
  level.skew_ms = hi - lo;
  if (level.playing < level.members) {
    level.verdict = SyncVerdict::kSettling;
  } else if (!finite || level.skew_ms > kSkewTargetMs) {
    level.verdict = SyncVerdict::kOutOfSync;
  } else {
    level.verdict = level.skew_ms <= kSkewTightMs ? SyncVerdict::kInSync : SyncVerdict::kAcceptable;
  }
  return level;
}

}  // namespace huysync::api
