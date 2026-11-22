// Battery-aware groups: warnings as a speaker runs down, a fade out of the group before it cuts out, and its
// return once charged. Runs on the zone's tick, on the control thread.
#include <cmath>

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

constexpr Duration kFade = std::chrono::seconds(3);

std::string name_of(const ServerContext& ctx, const DeviceId& id) {
  if (const auto n = ctx.names.find(id.str()); n != ctx.names.end()) return n->second;
  if (const auto o = ctx.engine.output(id); o && !o->name.empty()) return o->name;
  if (const auto r = ctx.remembered.find(id.str()); r != ctx.remembered.end() && r->second.contains("name"))
    return r->second["name"].get<std::string>();
  return id.str();
}

// "Kitchen radio is at 18 %, about 40 minutes left."
std::string say(const ServerContext& ctx, const DeviceId& id, int percent, BatteryChange change) {
  std::string s = name_of(ctx, id);
  switch (change) {
    case BatteryChange::kLeave:
      return s + " is nearly empty (" + std::to_string(percent) +
             " %): it fades out of the group and comes "
             "back when it is charged";
    case BatteryChange::kCharged:
      return s + " is charged (" + std::to_string(percent) + " %)";
    default:
      break;
  }
  s += " is at " + std::to_string(percent) + " %";
  if (const auto left = ctx.battery.time_left(id)) {
    s += ", about " + std::to_string(static_cast<int>(std::max(1.0, std::floor(to_seconds(*left) / 60.0)))) +
         " minutes left";
  }
  return s;
}

void announce(ServerContext& ctx, const DeviceId& id, int percent, BatteryChange change) {
  Json ev{{"id", id.str()},
          {"percent", percent},
          {"change", std::string(to_string(change))},
          {"level", std::string(to_string(ctx.battery.level(id)))},
          {"text", say(ctx, id, percent, change)}};
  if (const auto left = ctx.battery.time_left(id)) ev["minutes_left"] = std::floor(to_seconds(*left) / 60.0);
  ctx.broadcast(make_event("battery", ev));
}

// One step of a fade: even steps in decibels, 60 dB down at the end; then it leaves the group, and what is
// remembered for its return has its own volume, not the faded one.
void step_fade(ServerContext& ctx, const DeviceId& id, const ServerContext::BatteryFade& f, TimePoint now) {
  const double t = std::min(1.0, to_seconds(now - f.from) / to_seconds(kFade));
  if (t < 1.0) {
    (void)update_params(
        ctx, id, [&](dsp::ChainParams& p) { p.gain = static_cast<float>(f.gain * std::pow(1e-3, t)); });
    return;
  }
  ctx.remember_members(false);
  (void)ctx.engine.remove_output(id);
  if (auto r = ctx.remembered.find(id.str()); r != ctx.remembered.end()) {
    r->second["gain"] = f.gain;
    ctx.remembered_dirty = true;
  }
  ctx.battery_left.insert(id);
  ctx.broadcast(make_event("group_changed", Json{{"removed", id.str()}, {"battery", true}}));
}

}  // namespace

void tick_battery(ServerContext& ctx, TimePoint now) {
  // Fades in progress first: an output that went away meanwhile has nothing left to fade.
  for (auto it = ctx.battery_fades.begin(); it != ctx.battery_fades.end();) {
    if (!ctx.engine.output(it->first)) {
      it = ctx.battery_fades.erase(it);
      continue;
    }
    const auto id = it->first;
    const auto fade = it->second;
    const bool done = now - fade.from >= kFade;
    step_fade(ctx, id, fade, now);
    it = done ? ctx.battery_fades.erase(it) : std::next(it);
  }
  if (!ctx.services.bluetooth) return;
  // Readings for the group's speakers and for those that left to charge.
  std::set<DeviceId> watched = ctx.battery_left;
  for (const auto& o : ctx.engine.outputs()) watched.insert(o.id);
  for (const auto& id : watched) {
    const auto b = battery_of(ctx, id);
    if (!b) continue;
    const auto change = ctx.battery.update(id, *b, now);
    if (change == BatteryChange::kNone) continue;
    if (change == BatteryChange::kLeave) {
      // Leaving only makes sense while another output keeps playing; alone, it just says so.
      const auto o = ctx.engine.output(id);
      if (o && ctx.engine.outputs().size() >= 2 && !ctx.battery_fades.contains(id))
        ctx.battery_fades[id] = ServerContext::BatteryFade{now, o->params.gain};
    } else if (change == BatteryChange::kCharged && ctx.battery_left.erase(id) > 0) {
      (void)join_known(ctx, id);  // when automatic joining is on; otherwise it is only announced
    }
    announce(ctx, id, *b, change);
  }
}

}  // namespace huysync::api::detail
