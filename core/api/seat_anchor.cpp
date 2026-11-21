#include "huysync/api/seat_anchor.hpp"

namespace huysync::api {

Json anchor_seat(Json report, const KnownLatency& known) {
  Json* anchor = nullptr;
  double best = -1.0;
  double sum_before = 0.0;
  double sum_measured = 0.0;
  int n = 0;
  for (auto& d : report["devices"]) {
    if (!d.value("ok", false) || !d.contains("measured_ms")) continue;
    sum_before += d.value("latency_before_ms", 0.0);
    sum_measured += d["measured_ms"].get<double>();
    ++n;
    if (const auto trust = known(DeviceId{d.value("id", "")}); trust && *trust > best) {
      best = *trust;
      anchor = &d;
    }
  }
  double shift = 0.0;
  if (anchor) {
    shift = anchor->value("latency_before_ms", 0.0) - (*anchor)["measured_ms"].get<double>();
    report["anchor"] = anchor->value("id", "");
  } else if (n > 0) {
    shift = (sum_before - sum_measured) / n;
  }
  report["anchored"] = anchor != nullptr;
  report["shift_ms"] = shift;
  for (auto& d : report["devices"]) {
    if (!d.value("ok", false) || !d.contains("measured_ms")) continue;
    d["measured_ms"] = d["measured_ms"].get<double>() + shift;
    d["error_ms"] = d.value("error_ms", 0.0) + shift;
  }
  return report;
}

}  // namespace huysync::api
