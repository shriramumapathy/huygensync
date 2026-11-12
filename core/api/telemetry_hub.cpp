#include "huysync/api/telemetry_hub.hpp"

#include <cmath>

namespace huysync::api {

Status TelemetryHub::subscribe(ClientId client, double rate_hz, TimePoint now) {
  if (!(rate_hz > 0.0 && rate_hz <= kMaxTelemetryHz)) {
    return Error{ErrorCode::kOutOfRange, "telemetry rate must be within 0..20 Hz"};
  }
  const Duration period = from_seconds(1.0 / rate_hz);
  subs_[client] = Sub{period, now + period};
  return ok_status();
}

void TelemetryHub::unsubscribe(ClientId client) { subs_.erase(client); }

void TelemetryHub::tick(TimePoint now, const SendFn& send) {
  std::optional<Json> snap;  // built at most once per tick, shared by every due client
  for (auto& [client, sub] : subs_) {
    if (now < sub.next) continue;
    if (!snap) snap = make_notification("telemetry", snapshot_(now));
    send(client, *snap);
    sub.next += sub.period;
    if (sub.next <= now) sub.next = now + sub.period;  // a slow tick does not cause a burst
  }
}

}  // namespace huysync::api
