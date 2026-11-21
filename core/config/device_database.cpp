#include "huysync/config/device_database.hpp"

#include <algorithm>

namespace huysync::config {

using api::Json;

DeviceDatabase::DeviceDatabase(Store& store, const util::WallClock& wall) : store_(store), wall_(wall) {}

Status DeviceDatabase::load() {
  auto text = store_.read(kDeviceDbKey);
  const std::lock_guard lock(mutex_);
  devices_.clear();
  if (!text) return text.error().code == ErrorCode::kNotFound ? ok_status() : Status(text.error());
  const Json j = Json::parse(*text, nullptr, false);
  if (j.is_discarded() || !j.is_object())
    return Error{ErrorCode::kCorrupt, "device database is not valid JSON"};
  if (!j.contains("schema") || j["schema"] != kDeviceDbSchema || !j.contains("devices") ||
      !j["devices"].is_object()) {
    return Error{ErrorCode::kCorrupt, "device database has an unknown layout"};
  }
  std::map<DeviceId, std::vector<LatencyRecord>> loaded;
  for (const auto& [id, list] : j["devices"].items()) {
    if (!list.is_array() || id.empty() || id.size() > 128)
      return Error{ErrorCode::kCorrupt, "bad device entry"};
    for (const auto& e : list) {
      LatencyRecord r;
      try {
        r.codec = e.at("codec").get<std::string>();
        r.rate = e.at("rate").get<std::uint32_t>();
        r.latency_ms = e.at("latency_ms").get<double>();
        r.stddev_ms = e.at("stddev_ms").get<double>();
        r.source = e.at("source").get<std::string>();
        r.measured_at = e.at("measured_at").get<std::int64_t>();
        r.reconnects = e.value("reconnects", 0U);
      } catch (const Json::exception&) {
        return Error{ErrorCode::kCorrupt, "device database entry for " + id + " is malformed"};
      }
      if (!(r.latency_ms >= 0.0 && r.latency_ms <= to_ms(huysync::sync::kMaxDownstreamLatency)) ||
          !(r.stddev_ms >= 0.0)) {
        return Error{ErrorCode::kCorrupt, "device database value out of range for " + id};
      }
      loaded[DeviceId{id}].push_back(std::move(r));
    }
  }
  devices_ = std::move(loaded);
  return ok_status();
}

Status DeviceDatabase::quarantine_and_reset() {
  const std::lock_guard lock(mutex_);
  devices_.clear();
  return store_.quarantine(kDeviceDbKey);
}

Status DeviceDatabase::save_locked() {
  Json devices = Json::object();
  for (const auto& [id, list] : devices_) {
    Json arr = Json::array();
    for (const auto& r : list) {
      arr.push_back(Json{{"codec", r.codec},
                         {"rate", r.rate},
                         {"latency_ms", r.latency_ms},
                         {"stddev_ms", r.stddev_ms},
                         {"source", r.source},
                         {"measured_at", r.measured_at},
                         {"reconnects", r.reconnects}});
    }
    devices[id.str()] = std::move(arr);
  }
  last_write_ =
      store_.write(kDeviceDbKey, api::dump(Json{{"schema", kDeviceDbSchema}, {"devices", devices}}));
  return last_write_;
}

Status DeviceDatabase::put(const DeviceId& id, const LatencyRecord& r) {
  if (!(r.latency_ms >= 0.0 && r.latency_ms <= to_ms(huysync::sync::kMaxDownstreamLatency))) {
    return Error{ErrorCode::kOutOfRange, "latency must be within 0..2000 ms"};
  }
  const std::lock_guard lock(mutex_);
  auto& list = devices_[id];
  // One record per (codec, rate): a new measurement replaces the old one, keeping the reconnect count.
  auto it = std::find_if(list.begin(), list.end(),
                         [&](const LatencyRecord& x) { return x.codec == r.codec && x.rate == r.rate; });
  if (it != list.end()) {
    const auto reconnects = it->reconnects;
    *it = r;
    it->reconnects = std::max(reconnects, r.reconnects);
  } else {
    list.push_back(r);
  }
  return save_locked();
}

std::optional<LatencyRecord> DeviceDatabase::best(const DeviceId& id, std::string_view codec,
                                                  std::uint32_t rate) const {
  const std::lock_guard lock(mutex_);
  const auto it = devices_.find(id);
  if (it == devices_.end() || it->second.empty()) return std::nullopt;
  const auto rank = [](const std::string& s) {
    if (s == "acoustic") return 4;
    if (s == "manual") return 3;
    if (s == "delay_report") return 2;
    if (s == "database") return 1;
    return 0;  // imported
  };
  // A record for the asked codec beats one stored without a codec, whatever their sources.
  const auto exact = [&](const LatencyRecord& r) { return !codec.empty() && r.codec == codec; };
  const LatencyRecord* best = nullptr;
  for (const auto& r : it->second) {
    if (!codec.empty() && r.codec != codec && r.codec != "unknown") continue;
    if (rate != 0 && r.rate != rate && r.rate != 0) continue;
    if (best == nullptr || (exact(r) && !exact(*best)) ||
        (exact(r) == exact(*best) &&
         (rank(r.source) > rank(best->source) ||
          (rank(r.source) == rank(best->source) && r.measured_at > best->measured_at)))) {
      best = &r;
    }
  }
  if (best == nullptr) return std::nullopt;
  return *best;
}

std::vector<LatencyRecord> DeviceDatabase::records(const DeviceId& id) const {
  const std::lock_guard lock(mutex_);
  const auto it = devices_.find(id);
  return it == devices_.end() ? std::vector<LatencyRecord>{} : it->second;
}

std::optional<api::StoredLatency> DeviceDatabase::lookup(const DeviceId& id, std::string_view codec) {
  const auto r = best(id, codec);
  if (!r) return std::nullopt;
  return api::StoredLatency{from_ms(r->latency_ms), from_ms(r->stddev_ms), r->source};
}

std::optional<Duration> DeviceDatabase::latency(const DeviceId& id) {
  const auto r = best(id);
  if (!r) return std::nullopt;
  return from_ms(r->latency_ms);
}

void DeviceDatabase::record(const DeviceId& id, std::string_view codec, Duration latency, Duration stddev,
                            std::string_view source) {
  LatencyRecord r;
  if (!codec.empty()) r.codec = std::string(codec.substr(0, 16));
  r.latency_ms = to_ms(latency);
  r.stddev_ms = to_ms(stddev);
  r.source = std::string(source);
  r.measured_at = wall_.unix_seconds();
  (void)put(id, r);
}

void DeviceDatabase::note_reconnect(const DeviceId& id) {
  const std::lock_guard lock(mutex_);
  auto it = devices_.find(id);
  if (it == devices_.end()) return;
  for (auto& r : it->second) ++r.reconnects;
  (void)save_locked();
}

std::size_t DeviceDatabase::size() const {
  const std::lock_guard lock(mutex_);
  return devices_.size();
}

Status DeviceDatabase::last_write_status() const {
  const std::lock_guard lock(mutex_);
  return last_write_;
}

}  // namespace huysync::config
