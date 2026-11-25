// Command group: group (members, volume, kind).
#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {

void register_group_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method({"group.list", "The group's members with their live status, and the engine's.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       Json members = Json::array();
                       for (const auto& o : ctx.engine.outputs()) members.push_back(ctx.describe(o));
                       return Json{{"members", members},
                                   {"engine", to_json(ctx.engine.status())},
                                   {"group", ctx.group_summary()}};
                     });

  ex.register_method(
      {"group.add",
       "Adds an output to the group. A speakers group then measures itself unless told not to.",
       {param::device_id(),
        param::number("latency_ms", 0.0, to_ms(sync::kMaxDownstreamLatency))
            .optional()
            .note("the output's own delay, if known; absent: the best stored or reported value"),
        param::boolean("calibrate").optional().note("absent: true")}},
      [&ctx](const Args& a, const CallContext& call) -> Result<Json> {
        // The reply comes once the output is open: finding and opening it run off the control thread, so
        // other requests (a volume change, the state) are answered meanwhile.
        const DeviceId id = a.id();
        const auto latency = a.opt_num("latency_ms");
        const bool calibrate = a.opt_flag("calibrate").value_or(true);
        std::optional<Duration> l;
        if (latency) l = from_ms(*latency);
        add_to_group_async(ctx, id, l, std::nullopt,
                           [&ctx, id, explicit_latency = latency.has_value(), calibrate,
                            respond = call.defer()](const Status& s) {
                             if (!s) return respond(s.error());
                             ctx.broadcast(make_event("group_changed", Json{{"added", id.str()}}));
                             Json j = ctx.describe(*ctx.engine.output(id));
                             j["calibration"] = calibrate ? ctx.calibrate_after_add(id, explicit_latency)
                                                          : Json{{"skipped", "not asked for"}};
                             respond(std::move(j));
                           });
        return Json::object();
      });

  ex.register_method({"group.remove", "Takes an output out of the group.", {param::device_id()}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const DeviceId id = a.id();
                       // Still on its way in: it is not added when its device opens.
                       if (const auto it = ctx.joining.find(id);
                           it != ctx.joining.end() && !ctx.engine.output(id)) {
                         it->second.cancelled = true;
                         forget_member(ctx, id);
                         return Json{{"removed", id.str()}, {"cancelled_add", true}};
                       }
                       if (auto s = ctx.engine.remove_output(id); !s) return s.error();
                       // Taken out on purpose: it does not come back by itself.
                       forget_member(ctx, id);
                       ctx.broadcast(make_event("group_changed", Json{{"removed", id.str()}}));
                       return Json{{"removed", id.str()}};
                     });

  // What the group is made of, and whether joining it starts a measurement. Saved when there is a config
  // service; otherwise it lasts until the daemon stops.
  ex.register_method({"group.configure",
                      "What the group is made of, whether joining it starts a measurement, whether "
                      "outputs it had before join again by themselves, whether Bluetooth codecs are "
                      "chosen automatically so the group fits the radio, and whether timing is checked "
                      "quietly while music plays.",
                      {param::choice("kind", {"speakers", "earphones"}).optional(),
                       param::boolean("auto_calibrate").optional(), param::boolean("auto_join").optional(),
                       param::choice("codec_policy", {"fixed", "auto"}).optional(),
                       param::choice("start_source", {"loopback", "capture", "none"})
                           .optional()
                           .note("what the main zone plays when the daemon starts"),
                       param::boolean("self_heal")
                           .optional()
                           .note("check timing quietly while music plays; the microphone listens")}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       Json group = Json::object();
                       if (const auto kind = a.opt_str("kind")) group["kind"] = *kind;
                       if (const auto calibrate = a.opt_flag("auto_calibrate"))
                         group["auto_calibrate"] = *calibrate;
                       if (const auto join = a.opt_flag("auto_join")) group["auto_join"] = *join;
                       if (const auto policy = a.opt_str("codec_policy")) group["codec_policy"] = *policy;
                       if (const auto start = a.opt_str("start_source")) group["start_source"] = *start;
                       if (const auto heal = a.opt_flag("self_heal")) group["self_heal"] = *heal;
                       if (ctx.services.config && !group.empty()) {
                         auto saved = ctx.services.config->set(Json{{"group", group}});
                         if (!saved) return saved.error();
                       }
                       const bool was_joining = ctx.auto_join;
                       ctx.adopt_group_config(group);
                       if (ctx.auto_join && !was_joining) join_all_known(ctx, false);
                       if (!group.empty())
                         ctx.broadcast(make_event("group_changed", Json{{"configured", group}}));
                       return ctx.group_summary();
                     });

  ex.register_method({"group.set_volume",
                      "The volume of the whole group, as a linear gain.",
                      {param::number("gain", 0.0, Gain::kMaxLinear)}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const double gain = a.num("gain");
                       if (auto s = ctx.engine.set_master_gain(static_cast<float>(gain)); !s)
                         return s.error();
                       // The desktop's volume for the HuygenSync sink shows it too.
                       if (ctx.services.desktop_volume) ctx.services.desktop_volume->set(gain);
                       return Json{{"gain", gain}};
                     });
}

}  // namespace huysync::api::detail
