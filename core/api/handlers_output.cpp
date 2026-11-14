// Command groups: output (gain, mute, route, EQ, trim, latency) and group profiles.
#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

// Read-modify-write of one output's parameters on the control thread.
Result<Json> update_params(ServerContext& ctx, const DeviceId& id,
                           const std::function<void(dsp::ChainParams&)>& f) {
  const auto o = ctx.engine.output(id);
  if (!o) return Error{ErrorCode::kNotFound, "no such output in the group"};
  dsp::ChainParams p = o->params;
  f(p);
  if (auto s = ctx.engine.set_params(id, p); !s) return s.error();
  return ctx.describe(*ctx.engine.output(id));
}

Json profile_from_engine(ServerContext& ctx, const std::string& name) {
  Json members = Json::array();
  float volume = 1.0F;
  for (const auto& o : ctx.engine.outputs()) {
    volume = o.params.master_gain;
    members.push_back(Json{{"id", o.id.str()},
                           {"gain", o.params.gain},
                           {"muted", o.params.muted},
                           {"route", std::string(dsp::to_string(o.params.route))},
                           {"trim_ms", to_ms(ctx.offsets.trim(o.id))},
                           {"eq", eq_to_json(o.params.eq)}});
  }
  return Json{{"name", name},
              {"members", members},
              {"volume", volume},
              {"latency_mode", std::string(sync::to_string(ctx.engine.status().latency_mode))}};
}

Result<Json> apply_profile(ServerContext& ctx, const Json& prof) {
  ParamReader r(prof);
  const auto name = r.string("name", 64);
  const auto members = r.array("members", 32);
  const auto volume = r.number("volume", 0.0, Gain::kMaxLinear);
  const auto mode = r.choice("latency_mode", {"low", "balanced", "safe", "custom"});
  if (auto s = r.finish(); !s) return Error{ErrorCode::kCorrupt, "profile is invalid: " + s.error().message};
  // Validate every member before changing anything.
  struct Member {
    DeviceId id;
    dsp::ChainParams params;
    Duration trim;
  };
  std::vector<Member> list;
  for (const auto& m : *members) {
    ParamReader mr(m);
    const auto id = mr.device_id();
    const auto gain = mr.number("gain", 0.0, Gain::kMaxLinear);
    const auto muted = mr.boolean("muted");
    const auto route = mr.choice("route", {"stereo", "left", "right", "mono"});
    const auto trim = mr.number("trim_ms", -to_ms(sync::kMaxTrim), to_ms(sync::kMaxTrim));
    const auto eq = mr.array("eq", dsp::kMaxEqBands);
    if (auto s = mr.finish(); !s)
      return Error{ErrorCode::kCorrupt, "profile member is invalid: " + s.error().message};
    auto eqs = eq_from_json(*eq);
    if (!eqs) return Error{ErrorCode::kCorrupt, "profile EQ is invalid: " + eqs.error().message};
    dsp::ChainParams p;
    p.gain = static_cast<float>(*gain);
    p.muted = *muted;
    p.route = *dsp::route_mode_from_string(*route);
    p.eq = *eqs;
    list.push_back(Member{*id, p, from_ms(*trim)});
  }
  // Replace the group.
  for (const auto& o : ctx.engine.outputs()) (void)ctx.engine.remove_output(o.id);
  if (*mode != "custom") (void)ctx.engine.set_latency_mode(*sync::latency_mode_from_string(*mode));
  (void)ctx.engine.set_master_gain(static_cast<float>(*volume));
  Json missing = Json::array();
  for (const auto& m : list) {
    (void)ctx.offsets.set_trim(m.id, m.trim);
    if (auto s = add_to_group(ctx, m.id, std::nullopt); !s) {
      missing.push_back(m.id.str());
      continue;
    }
    (void)ctx.engine.set_params(m.id, m.params);
  }
  return Json{{"loaded", *name}, {"missing", missing}};
}

}  // namespace

void register_output_commands(CommandExecutor& ex, ServerContext& ctx) {
  const auto in_group = [&ctx](const DeviceId& id) -> Status {
    if (!ctx.engine.output(id)) return Error{ErrorCode::kNotFound, "no such output in the group"};
    return ok_status();
  };

  ex.register_method({"output.set_gain",
                      "One output's volume, as a linear gain.",
                      {param::device_id(), param::number("gain", 0.0, Gain::kMaxLinear)}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto gain = static_cast<float>(a.num("gain"));
                       return update_params(ctx, a.id(), [gain](dsp::ChainParams& c) { c.gain = gain; });
                     });

  ex.register_method({"output.mute",
                      "Silences one output, or lets it play again.",
                      {param::device_id(), param::boolean("muted")}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const bool muted = a.flag("muted");
                       return update_params(ctx, a.id(), [muted](dsp::ChainParams& c) { c.muted = muted; });
                     });

  ex.register_method({"output.set_route",
                      "Which of the source's channels one output plays.",
                      {param::device_id(), param::choice("route", {"stereo", "left", "right", "mono"})}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto route = *dsp::route_mode_from_string(a.str("route"));
                       return update_params(ctx, a.id(), [route](dsp::ChainParams& c) { c.route = route; });
                     });

  ex.register_method({"output.set_eq",
                      "Replaces one output's equaliser. An empty list switches it off.",
                      {param::device_id(), param::array("bands", dsp::kMaxEqBands).of(eq_band_fields())}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       auto eq = eq_from_json(a.json("bands"));
                       if (!eq) return eq.error();
                       return update_params(ctx, a.id(), [&eq](dsp::ChainParams& c) { c.eq = *eq; });
                     });

  ex.register_method(
      {"output.set_trim",
       "A correction added to one output's delay, set by ear. Kept apart from the measured delay.",
       {param::device_id(), param::number("trim_ms", -to_ms(sync::kMaxTrim), to_ms(sync::kMaxTrim))}},
      [&ctx, in_group](const Args& a, const CallContext&) -> Result<Json> {
        const DeviceId id = a.id();
        if (auto s = in_group(id); !s) return s.error();
        if (auto s = ctx.offsets.set_trim(id, from_ms(a.num("trim_ms"))); !s) return s.error();
        if (auto s = ctx.apply_latency(id); !s) return s.error();
        return ctx.describe(*ctx.engine.output(id));
      });

  ex.register_method(
      {"output.set_latency",
       "States one output's own delay, as a manual measurement; it is saved for the device.",
       {param::device_id(), param::number("latency_ms", 0.0, to_ms(sync::kMaxDownstreamLatency))}},
      [&ctx, in_group](const Args& a, const CallContext&) -> Result<Json> {
        const DeviceId id = a.id();
        const Duration latency = from_ms(a.num("latency_ms"));
        if (auto s = in_group(id); !s) return s.error();
        ctx.estimator.set(id, sync::LatencySource::kCached, latency, Duration{0});
        if (ctx.services.latencies) ctx.services.latencies->record(id, latency, Duration{0}, "manual");
        if (auto s = ctx.adopt_estimate(id); !s) return s.error();
        return ctx.describe(*ctx.engine.output(id));
      });

  ex.register_method(
      {"group.save_profile", "Saves the group as it is now under a name.", {param::string("name", 64)}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const std::string& name = a.str("name");
        if (!ctx.services.profiles) return Error{ErrorCode::kUnavailable, "profiles are not available"};
        if (auto s = ctx.services.profiles->save(name, profile_from_engine(ctx, name)); !s) return s.error();
        return Json{{"saved", name}};
      });

  ex.register_method(
      {"group.load_profile", "Replaces the group with a saved profile.", {param::string("name", 64)}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const std::string& name = a.str("name");
        if (!ctx.services.profiles) return Error{ErrorCode::kUnavailable, "profiles are not available"};
        auto prof = ctx.services.profiles->load(name);
        if (!prof) return prof.error();
        auto res = apply_profile(ctx, *prof);
        if (res) ctx.broadcast(make_event("group_changed", Json{{"profile", name}}));
        return res;
      });

  ex.register_method({"group.list_profiles", "The names of the saved profiles.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       if (!ctx.services.profiles)
                         return Error{ErrorCode::kUnavailable, "profiles are not available"};
                       Json names = Json::array();
                       for (const auto& n : ctx.services.profiles->list()) names.push_back(n);
                       return Json{{"profiles", names}};
                     });
}

}  // namespace huysync::api::detail
