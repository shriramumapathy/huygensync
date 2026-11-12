// TelemetryHub: per-client subscriptions with a rate of up to 20 Hz. On each control-thread tick it sends
// a snapshot to every client whose next delivery is due. Snapshots are built from the engine's lock-free
// status (seqlocks), never by touching audio buffers.
// Thread-safety: used only on the control thread. Not real-time safe.
#pragma once

#include <functional>
#include <map>

#include "huysync/api/protocol.hpp"
#include "huysync/api/transport.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

inline constexpr double kMaxTelemetryHz = 20.0;

class TelemetryHub {
 public:
  using SnapshotFn = std::function<Json(TimePoint)>;
  using SendFn = std::function<void(ClientId, const Json&)>;

  explicit TelemetryHub(SnapshotFn snapshot) : snapshot_(std::move(snapshot)) {}

  Status subscribe(ClientId client, double rate_hz, TimePoint now);
  void unsubscribe(ClientId client);
  [[nodiscard]] std::size_t subscribers() const noexcept { return subs_.size(); }
  void tick(TimePoint now, const SendFn& send);

 private:
  struct Sub {
    Duration period;
    TimePoint next;
  };
  SnapshotFn snapshot_;
  std::map<ClientId, Sub> subs_;
};

}  // namespace huysync::api
