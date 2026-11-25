// Hot-plug: what the API does when a provider reports a device, and the list of outputs the group has had
// (what an output that appears again joins with). Runs on the executor's thread, like every handler.
#include <algorithm>

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

// Writes to the member store are at most this often; the last change is written when the server stops.
constexpr Duration kRememberEvery = std::chrono::seconds(1);

std::string_view change_name(device::DeviceChange c) {
  switch (c) {
    case device::DeviceChange::kAdded:
      return "added";
    case device::DeviceChange::kRemoved:
      return "removed";
    case device::DeviceChange::kChanged:
      return "changed";
  }
  return "changed";
}

}  // namespace

void ServerContext::load_remembered() {
  if (!services.members) return;
  const auto stored = services.members->load();
  if (!stored || !stored->is_array()) return;  // nothing usable: the group starts with no history
  for (const auto& m : *stored) {
    // Entries this build cannot read are left out rather than failing the start.
    if (!member_from_json(m)) continue;
    remembered[m["id"].get<std::string>()] = m;
  }
}

void ServerContext::remember_members(bool flush) {
  for (const auto& o : engine.outputs()) {
    Json m = member_to_json(*this, o);
    auto& slot = remembered[o.id.str()];
    if (slot != m) {
      slot = std::move(m);
      remembered_dirty = true;
    }
  }
  if (!remembered_dirty || !services.members) return;
  const TimePoint now = clock.now();
  if (!flush && now - remembered_saved < kRememberEvery) return;
  Json all = Json::array();
  for (const auto& [id, m] : remembered) all.push_back(m);
  // A failed write is tried again with the next change; the group keeps working either way.
  if (services.members->save(all)) remembered_dirty = false;
  remembered_saved = now;
}

bool join_known(ServerContext& ctx, const DeviceId& id) {
  if (!ctx.auto_join || ctx.engine.output(id)) return false;
  const auto it = ctx.remembered.find(id.str());
  if (it == ctx.remembered.end()) return false;
  const auto m = member_from_json(it->second);
  if (!m) return false;
  (void)ctx.offsets.set_trim(m->id, m->trim);
  if (!add_to_group(ctx, m->id, std::nullopt, &m->params)) return false;
  // No measurement here: the output had its latency before, and a sweep would interrupt the music.
  ctx.broadcast(make_event("group_changed", Json{{"added", id.str()}, {"auto", true}}));
  return true;
}

void join_known_async(ServerContext& ctx, const DeviceId& id, std::function<void()> joined) {
  if (!ctx.auto_join || ctx.engine.output(id) || ctx.joining.contains(id)) return;
  const auto it = ctx.remembered.find(id.str());
  if (it == ctx.remembered.end()) return;
  const auto m = member_from_json(it->second);
  if (!m) return;
  (void)ctx.offsets.set_trim(m->id, m->trim);
  add_to_group_async(ctx, m->id, std::nullopt, m->params,
                     [&ctx, id, joined = std::move(joined)](const Status& s) {
                       if (!s) return;
                       // No measurement here: the output had its latency before, and a sweep would interrupt
                       // the music.
                       ctx.broadcast(make_event("group_changed", Json{{"added", id.str()}, {"auto", true}}));
                       if (joined) joined();
                     });
}

void join_all_known(ServerContext& ctx, bool now) {
  std::vector<DeviceId> ids;
  for (const auto& [id, m] : ctx.remembered) ids.emplace_back(id);
  for (const auto& id : ids) {
    if (now)
      (void)join_known(ctx, id);
    else
      join_known_async(ctx, id, nullptr);
  }
}

void forget_member(ServerContext& ctx, const DeviceId& id) {
  if (ctx.remembered.erase(id.str()) > 0) ctx.remembered_dirty = true;
  ctx.battery_left.erase(id);  // taken out on purpose: it does not come back when it is charged either
  ctx.health.forget(id);
}

void on_device_change(ServerContext& ctx, device::DeviceChange change, const device::DeviceInfo& info) {
  if (change == device::DeviceChange::kAdded) {
    if (ctx.engine.output(info.id)) {
      // A member that was lost is back: reopen it now rather than when its backoff runs out.
      (void)ctx.engine.retry_output(info.id);
      heal_trigger(ctx, info.id, HealTrigger::kReconnect);
    } else {
      // Found and opened off the control thread; checked once it has joined.
      join_known_async(ctx, info.id,
                       [&ctx, id = info.id] { heal_trigger(ctx, id, HealTrigger::kReconnect); });
    }
  }
  if (change == device::DeviceChange::kChanged && ctx.engine.output(info.id) && info.reported_latency) {
    const auto before = ctx.estimator.from(info.id, sync::LatencySource::kDelayReport);
    if (before && std::chrono::abs(*info.reported_latency - before->value) > std::chrono::milliseconds(2))
      heal_trigger(ctx, info.id, HealTrigger::kDelayReport);
  }
  ctx.broadcast(make_event("device_changed", Json{{"change", std::string(change_name(change))},
                                                  {"id", info.id.str()},
                                                  {"name", info.name},
                                                  {"kind", std::string(device::to_string(info.kind))},
                                                  {"known", ctx.remembered.contains(info.id.str())},
                                                  {"in_group", ctx.engine.output(info.id).has_value()},
                                                  // on its way in: found and opened off the control thread
                                                  {"joining", ctx.joining.contains(info.id)}}));
}

std::optional<device::BluetoothDevice> bluetooth_of(const ServerContext& ctx, const DeviceId& id) {
  if (!ctx.services.bluetooth) return std::nullopt;
  // Bluetooth outputs are named by their address, alone or after a backend's prefix.
  const std::string& s = id.str();
  constexpr std::size_t kAddressLength = 17;
  if (s.size() < kAddressLength) return std::nullopt;
  const std::string_view address = std::string_view(s).substr(s.size() - kAddressLength);
  if (!device::is_valid_bluetooth_address(address)) return std::nullopt;
  if (s.size() > kAddressLength && s[s.size() - kAddressLength - 1] != ':') return std::nullopt;
  for (auto& d : ctx.services.bluetooth->devices()) {
    if (d.address.str() == address) return std::move(d);
  }
  return std::nullopt;
}

std::string codec_of(const ServerContext& ctx, const DeviceId& id) {
  const auto d = bluetooth_of(ctx, id);
  if (!d || !d->codec) return {};
  if (*d->codec != device::Codec::kOther) return std::string(device::to_string(*d->codec));
  std::string name;
  for (const char c : d->codec_name) {
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')
      name += static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
  }
  return name;
}

void seed_from_database(ServerContext& ctx, const DeviceId& id) {
  if (!ctx.services.latencies) return;
  const auto s = ctx.services.latencies->lookup(id, codec_of(ctx, id));
  if (!s) return;
  const auto src = (s->source == "acoustic" || s->source == "manual") ? sync::LatencySource::kCached
                   : s->source == "delay_report"                      ? sync::LatencySource::kDelayReport
                                                                      : sync::LatencySource::kDatabase;
  ctx.estimator.set(id, src, s->value, s->stddev);
}

std::optional<int> battery_of(const ServerContext& ctx, const DeviceId& id) {
  const auto d = bluetooth_of(ctx, id);
  if (!d || !d->battery) return std::nullopt;
  return static_cast<int>(*d->battery);
}

}  // namespace huysync::api::detail
