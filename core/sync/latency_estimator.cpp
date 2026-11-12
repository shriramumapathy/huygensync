#include "huysync/sync/latency_estimator.hpp"

namespace huysync::sync {

std::string_view to_string(LatencySource s) noexcept {
  switch (s) {
    case LatencySource::kAcoustic:
      return "acoustic";
    case LatencySource::kCached:
      return "cached";
    case LatencySource::kDelayReport:
      return "delay_report";
    case LatencySource::kDatabase:
      return "database";
  }
  return "unknown";
}

namespace {
double base_confidence(LatencySource s) {
  switch (s) {
    case LatencySource::kAcoustic:
      return 0.95;
    case LatencySource::kCached:
      return 0.8;
    case LatencySource::kDelayReport:
      return 0.5;
    case LatencySource::kDatabase:
      return 0.3;
  }
  return 0.0;
}
}  // namespace

void LatencyEstimator::set(const DeviceId& id, LatencySource source, Duration value, Duration stddev) {
  LatencyEstimate e;
  e.value = value;
  e.stddev = stddev < Duration{0} ? -stddev : stddev;
  e.source = source;
  // Every 2 ms of uncertainty halves the confidence.
  e.confidence = base_confidence(source) / (1.0 + to_ms(e.stddev) / 2.0);
  entries_[id][source] = e;
}

void LatencyEstimator::clear(const DeviceId& id, LatencySource source) {
  if (auto it = entries_.find(id); it != entries_.end()) it->second.erase(source);
}

void LatencyEstimator::forget(const DeviceId& id) { entries_.erase(id); }

std::optional<LatencyEstimate> LatencyEstimator::estimate(const DeviceId& id) const {
  const auto it = entries_.find(id);
  if (it == entries_.end() || it->second.empty()) return std::nullopt;
  return it->second.rbegin()->second;  // highest-ranked source present
}

std::optional<LatencyEstimate> LatencyEstimator::from(const DeviceId& id, LatencySource source) const {
  const auto it = entries_.find(id);
  if (it == entries_.end()) return std::nullopt;
  const auto s = it->second.find(source);
  if (s == it->second.end()) return std::nullopt;
  return s->second;
}

}  // namespace huysync::sync
