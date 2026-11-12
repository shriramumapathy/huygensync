// LatencyEstimator: the downstream latency L_d of each device, fused from ranked sources (architecture
// section 7). Each estimate keeps its value, its uncertainty and where it came from.
//   acoustic (measured this session) > cached (a stored measurement) > delay report (what the speaker
//   declares) > database (typical for the model) > nothing.
// A failed calibration simply never calls set(kAcoustic): the previous estimate stays in place.
// Manual trim is not a source here; it is added on top of whatever this returns (OffsetStore).
// Thread-safety: not thread-safe; owned by the control thread. Not real-time safe.
#pragma once

#include <map>
#include <optional>
#include <string_view>

#include "huysync/util/types.hpp"

namespace huysync::sync {

enum class LatencySource : std::uint8_t { kDatabase = 1, kDelayReport = 2, kCached = 3, kAcoustic = 4 };
std::string_view to_string(LatencySource s) noexcept;

struct LatencyEstimate {
  Duration value{0};
  Duration stddev{0};
  LatencySource source = LatencySource::kDatabase;
  double confidence = 0.0;  // 0..1: source quality, reduced by uncertainty
};

class LatencyEstimator {
 public:
  void set(const DeviceId& id, LatencySource source, Duration value, Duration stddev);
  void clear(const DeviceId& id, LatencySource source);
  void forget(const DeviceId& id);
  [[nodiscard]] std::optional<LatencyEstimate> estimate(const DeviceId& id) const;
  [[nodiscard]] std::optional<LatencyEstimate> from(const DeviceId& id, LatencySource source) const;

 private:
  std::map<DeviceId, std::map<LatencySource, LatencyEstimate>> entries_;
};

}  // namespace huysync::sync
