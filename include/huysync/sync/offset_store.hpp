// OffsetStore: absolute downstream latencies and user trims per device, and the single function that turns
// them into per-device targets for a group (finding 24: normalisation happens in exactly one place, and
// stored values are absolute, never relative to a session baseline).
// Contract: every value is range-checked on the way in (finding 3: offsets are bounded). Out-of-range input
// is rejected, not clamped.
// Thread-safety: not thread-safe; owned by the control thread. Not real-time safe (allocates).
#pragma once

#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "huysync/sync/schedule.hpp"
#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::sync {

inline constexpr Duration kMaxTrim = std::chrono::milliseconds(500);

struct DeviceTarget {
  DeviceId id;
  Duration effective_latency{};  // absolute latency + trim, never negative
  Duration normalised_offset{};  // effective latency minus the group's smallest; the fastest device is 0
  bool latency_known = false;
};

struct GroupTargets {
  Duration group_latency{};
  std::vector<DeviceTarget> devices;
};

class OffsetStore {
 public:
  Status set_latency(const DeviceId& id, Duration absolute);
  Status set_trim(const DeviceId& id, Duration trim);
  void forget(const DeviceId& id);
  [[nodiscard]] std::optional<Duration> latency(const DeviceId& id) const;
  [[nodiscard]] Duration trim(const DeviceId& id) const;

  // The one normalisation path. Devices with no known latency use `unknown_latency`.
  [[nodiscard]] Result<GroupTargets> targets(std::span<const DeviceId> group, LatencyMode mode,
                                             std::optional<Duration> custom_latency = std::nullopt,
                                             Duration unknown_latency = Duration{0}) const;

 private:
  struct Entry {
    std::optional<Duration> latency;
    Duration trim{0};
  };
  std::unordered_map<DeviceId, Entry> entries_;
};

}  // namespace huysync::sync
