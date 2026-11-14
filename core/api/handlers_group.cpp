// Command group: group (members, volume, kind).
#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {

void register_group_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method("group.list", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    Json members = Json::array();
    for (const auto& o : ctx.engine.outputs()) members.push_back(ctx.describe(o));
    return Json{
        {"members", members}, {"engine", to_json(ctx.engine.status())}, {"group", ctx.group_summary()}};
  });

  ex.register_method("group.add", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto id = read_device_id(r);
    const auto latency = r.number("latency_ms", 0.0, to_ms(sync::kMaxDownstreamLatency), false);
    const auto calibrate = r.boolean("calibrate", false);
    if (auto s = r.finish(); !s) return s.error();
    std::optional<Duration> l;
    if (latency) l = from_ms(*latency);
    if (auto s = add_to_group(ctx, *id, l); !s) return s.error();
    ctx.broadcast(make_event("group_changed", Json{{"added", id->str()}}));
    Json j = ctx.describe(*ctx.engine.output(*id));
    j["calibration"] = calibrate.value_or(true) ? ctx.calibrate_after_add(*id, latency.has_value())
                                                : Json{{"skipped", "not asked for"}};
    return j;
  });

  ex.register_method("group.remove", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto id = read_device_id(r);
    if (auto s = r.finish(); !s) return s.error();
    if (auto s = ctx.engine.remove_output(*id); !s) return s.error();
    ctx.broadcast(make_event("group_changed", Json{{"removed", id->str()}}));
    return Json{{"removed", id->str()}};
  });

  // What the group is made of, and whether joining it starts a measurement. Saved when there is a config
  // service; otherwise it lasts until the daemon stops.
  ex.register_method("group.configure", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto kind = r.choice("kind", {"speakers", "earphones"}, false);
    const auto calibrate = r.boolean("auto_calibrate", false);
    if (auto s = r.finish(); !s) return s.error();
    Json group = Json::object();
    if (kind) group["kind"] = *kind;
    if (calibrate) group["auto_calibrate"] = *calibrate;
    if (ctx.services.config && !group.empty()) {
      auto saved = ctx.services.config->set(Json{{"group", group}});
      if (!saved) return saved.error();
    }
    ctx.adopt_group_config(group);
    if (!group.empty()) ctx.broadcast(make_event("group_changed", Json{{"configured", group}}));
    return ctx.group_summary();
  });

  ex.register_method("group.set_volume", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto gain = r.number("gain", 0.0, Gain::kMaxLinear);
    if (auto s = r.finish(); !s) return s.error();
    if (auto s = ctx.engine.set_master_gain(static_cast<float>(*gain)); !s) return s.error();
    return Json{{"gain", *gain}};
  });
}

}  // namespace huysync::api::detail
