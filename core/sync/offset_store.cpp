#include "huysync/sync/offset_store.hpp"

#include <algorithm>

namespace huysync::sync {

Status OffsetStore::set_latency(const DeviceId& id, Duration absolute) {
  if (absolute < Duration{0} || absolute > kMaxDownstreamLatency) {
    return Error{ErrorCode::kOutOfRange, "latency must be within 0..2000 ms"};
  }
  entries_[id].latency = absolute;
  return ok_status();
}

Status OffsetStore::set_trim(const DeviceId& id, Duration trim) {
  if (trim < -kMaxTrim || trim > kMaxTrim)
    return Error{ErrorCode::kOutOfRange, "trim must be within +/-500 ms"};
  entries_[id].trim = trim;
  return ok_status();
}

void OffsetStore::forget(const DeviceId& id) { entries_.erase(id); }

std::optional<Duration> OffsetStore::latency(const DeviceId& id) const {
  const auto it = entries_.find(id);
  return it == entries_.end() ? std::nullopt : it->second.latency;
}

Duration OffsetStore::trim(const DeviceId& id) const {
  const auto it = entries_.find(id);
  return it == entries_.end() ? Duration{0} : it->second.trim;
}

Result<GroupTargets> OffsetStore::targets(std::span<const DeviceId> group, LatencyMode mode,
                                          std::optional<Duration> custom_latency,
                                          Duration unknown_latency) const {
  GroupTargets out;
  std::vector<Duration> effective;
  out.devices.reserve(group.size());
  for (const DeviceId& id : group) {
    DeviceTarget t;
    t.id = id;
    const auto it = entries_.find(id);
    const std::optional<Duration> l = it == entries_.end() ? std::nullopt : it->second.latency;
    const Duration tr = it == entries_.end() ? Duration{0} : it->second.trim;
    t.latency_known = l.has_value();
    t.effective_latency = std::clamp(l.value_or(unknown_latency) + tr, Duration{0}, kMaxDownstreamLatency);
    effective.push_back(t.effective_latency);
    out.devices.push_back(std::move(t));
  }
  const Duration fastest =
      effective.empty() ? Duration{0} : *std::min_element(effective.begin(), effective.end());
  for (auto& d : out.devices) d.normalised_offset = d.effective_latency - fastest;
  auto g = group_latency(effective, mode, custom_latency);
  if (!g) return g.error();
  out.group_latency = *g;
  return out;
}

}  // namespace huysync::sync
