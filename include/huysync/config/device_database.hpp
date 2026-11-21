// DeviceDatabase: what is known about each device's downstream latency, per codec and rate, persisted as
// JSON ("devices.json" in the state store):
//   {"schema":1,"devices":{"AA:BB:..":[{"codec":"sbc","rate":48000,"latency_ms":182.5,"stddev_ms":0.4,
//     "source":"acoustic","measured_at":1790000000,"reconnects":3}]}}
// Values are absolute latencies, never relative to a session (finding 24). Implements the API's
// LatencyDatabase. Every record() is written through atomically.
// Thread-safety: internally synchronised. Not real-time safe.
#pragma once

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "huysync/api/services.hpp"
#include "huysync/config/store.hpp"
#include "huysync/sync/schedule.hpp"
#include "huysync/util/wall_clock.hpp"

namespace huysync::config {

inline constexpr int kDeviceDbSchema = 1;
inline constexpr const char* kDeviceDbKey = "devices.json";

struct LatencyRecord {
  std::string codec = "unknown";
  std::uint32_t rate = 0;
  double latency_ms = 0.0;
  double stddev_ms = 0.0;
  std::string source;  // acoustic | delay_report | database | manual | imported
  std::int64_t measured_at = 0;
  std::uint32_t reconnects = 0;
  bool operator==(const LatencyRecord&) const = default;
};

class DeviceDatabase final : public api::LatencyDatabase {
 public:
  DeviceDatabase(Store& store, const util::WallClock& wall);

  // Loads from the store. A missing file is an empty database; a corrupt one is kCorrupt (and stays on
  // disk until quarantine_and_reset() is called).
  Status load();
  Status quarantine_and_reset();

  std::optional<api::StoredLatency> lookup(const DeviceId& id, std::string_view codec) override;
  std::optional<Duration> latency(const DeviceId& id);
  void record(const DeviceId& id, std::string_view codec, Duration latency, Duration stddev,
              std::string_view source) override;

  Status put(const DeviceId& id, const LatencyRecord& r);
  [[nodiscard]] std::optional<LatencyRecord> best(const DeviceId& id, std::string_view codec = {},
                                                  std::uint32_t rate = 0) const;
  [[nodiscard]] std::vector<LatencyRecord> records(const DeviceId& id) const;
  void note_reconnect(const DeviceId& id);
  [[nodiscard]] std::size_t size() const;
  [[nodiscard]] Status last_write_status() const;

 private:
  Status save_locked();
  Store& store_;
  const util::WallClock& wall_;
  mutable std::mutex mutex_;
  std::map<DeviceId, std::vector<LatencyRecord>> devices_;
  Status last_write_;
};

}  // namespace huysync::config
