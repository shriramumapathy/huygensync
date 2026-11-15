#include "huysync/api/health.hpp"

namespace huysync::api {

std::string_view to_string(Health h) noexcept {
  switch (h) {
    case Health::kGood:
      return "good";
    case Health::kFair:
      return "fair";
    case Health::kPoor:
      return "poor";
  }
  return "good";
}

Health rate_health(const HealthWindow& w) noexcept {
  const std::uint64_t glitches = w.xruns + w.resyncs;
  if (w.away || w.reconnects >= 2 || glitches >= 6) return Health::kPoor;
  if (w.reconnects == 1 || glitches >= 1) return Health::kFair;
  return Health::kGood;
}

void HealthTracker::update(const DeviceId& id, TimePoint now, std::uint64_t xruns, std::uint64_t resyncs,
                           std::uint64_t reconnects, bool away) {
  History& h = outputs_[id];
  h.away = away;
  const Sample s{now, xruns, resyncs, reconnects};
  if (!h.samples.empty()) {
    const Sample& last = h.samples.back();
    if (xruns < last.xruns || resyncs < last.resyncs || reconnects < last.reconnects) h.samples.clear();
  }
  // The newest counters always sit at the back; a new slot is opened once a second.
  if (h.samples.size() >= 2 && now - h.samples[h.samples.size() - 2].at < kSampleEvery) {
    h.samples.back() = s;
  } else {
    h.samples.push_back(s);
  }
  // Keep one sample at or before the start of the window as the baseline.
  while (h.samples.size() > 2 && h.samples[1].at <= now - kWindow) h.samples.pop_front();
}

HealthWindow HealthTracker::window(const DeviceId& id) const {
  const auto it = outputs_.find(id);
  if (it == outputs_.end() || it->second.samples.empty()) return {};
  const Sample& first = it->second.samples.front();
  const Sample& last = it->second.samples.back();
  return HealthWindow{last.xruns - first.xruns, last.resyncs - first.resyncs,
                      last.reconnects - first.reconnects, it->second.away};
}

}  // namespace huysync::api
