// Command groups: output (gain, mute, solo, matrix, balance, polarity, EQ, trim, latency) and profiles.
// Crossover, roles and presets are in handlers_frequency.cpp.
#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

dsp::MixSettings mix_from(const Args& a) {
  dsp::MixSettings m;
  m.ll = static_cast<float>(a.num("ll"));
  m.lr = static_cast<float>(a.num("lr"));
  m.rl = static_cast<float>(a.num("rl"));
  m.rr = static_cast<float>(a.num("rr"));
  return m;
}

Json profile_from_engine(ServerContext& ctx, const std::string& name) {
  Json members = Json::array();
  float volume = 1.0F;
  for (const auto& o : ctx.engine.outputs()) {
    volume = o.params.master_gain;
    Json m{{"id", o.id.str()},
           {"gain", o.params.gain},
           {"muted", o.params.muted},
           {"trim_ms", to_ms(ctx.offsets.trim(o.id))},
           {"eq", eq_to_json(o.params.eq)},
           {"crossover", crossover_to_json(o.params.crossover)}};
    add_mix(m, o.params.mix);  // solo and the equaliser bypass are for the moment and are not saved
    members.push_back(std::move(m));
  }
  return Json{{"name", name},
              {"members", members},
              {"volume", volume},
              {"group_eq", eq_to_json(ctx.engine.group_eq().eq)},
              {"latency_mode", std::string(sync::to_string(ctx.engine.status().latency_mode))}};
}

Result<Json> apply_profile(ServerContext& ctx, const Json& prof) {
  ParamReader r(prof);
  const auto name = r.string("name", 64);
  const auto members = r.array("members", 32);
  const auto volume = r.number("volume", 0.0, Gain::kMaxLinear);
  const auto mode = r.choice("latency_mode", {"low", "balanced", "safe", "custom"});
  // Profiles saved before the group had an equaliser have none.
  const auto group_bands = r.array("group_eq", dsp::kMaxEqBands, false);
  if (auto s = r.finish(); !s) return Error{ErrorCode::kCorrupt, "profile is invalid: " + s.error().message};
  // Validate everything before changing anything.
  auto group_eq = eq_from_json(group_bands.value_or(Json::array()));
  if (!group_eq)
    return Error{ErrorCode::kCorrupt, "profile group EQ is invalid: " + group_eq.error().message};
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
    // Profiles saved before the matrix existed have only the route.
    const auto route = mr.choice("route", {"stereo", "left", "right", "mono", "custom"});
    const auto matrix = mr.object("matrix", false);
    const auto balance = mr.number("balance", -1.0, 1.0, false);
    const auto inverted = mr.boolean("inverted", false);
    const auto trim = mr.number("trim_ms", -to_ms(sync::kMaxTrim), to_ms(sync::kMaxTrim));
    const auto eq = mr.array("eq", dsp::kMaxEqBands);
    const auto crossover = mr.object("crossover", false);
    if (auto s = mr.finish(); !s)
      return Error{ErrorCode::kCorrupt, "profile member is invalid: " + s.error().message};
    auto eqs = eq_from_json(*eq);
    if (!eqs) return Error{ErrorCode::kCorrupt, "profile EQ is invalid: " + eqs.error().message};
    dsp::ChainParams p;
    p.gain = static_cast<float>(*gain);
    p.muted = *muted;
    if (matrix) {
      const auto coeffs = check(matrix_fields(), *matrix);
      if (!coeffs) return Error{ErrorCode::kCorrupt, "profile matrix is invalid: " + coeffs.error().message};
      p.mix = mix_from(*coeffs);
    } else if (const auto preset = dsp::route_mode_from_string(*route)) {
      p.mix = dsp::mix_preset(*preset);
    } else {
      return Error{ErrorCode::kCorrupt, "profile member has a custom route and no matrix"};
    }
    p.mix.balance = static_cast<float>(balance.value_or(0.0));
    p.mix.inverted = inverted.value_or(false);
    p.eq = *eqs;
    if (crossover) {
      const auto fields = check(crossover_fields(), *crossover);
      if (!fields)
        return Error{ErrorCode::kCorrupt, "profile crossover is invalid: " + fields.error().message};
      p.crossover = crossover_from(*fields, {});
      if (auto s = dsp::validate(p.crossover); !s)
        return Error{ErrorCode::kCorrupt, "profile crossover is invalid: " + s.error().message};
    }
    list.push_back(Member{*id, p, from_ms(*trim)});
  }
  // Replace the group.
  for (const auto& o : ctx.engine.outputs()) (void)ctx.engine.remove_output(o.id);
  if (*mode != "custom") (void)ctx.engine.set_latency_mode(*sync::latency_mode_from_string(*mode));
  (void)ctx.engine.set_master_gain(static_cast<float>(*volume));
  (void)ctx.engine.set_group_eq({*group_eq, false});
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
                      "Which of the source's channels one output plays, by name: a preset of the matrix.",
                      {param::device_id(), param::choice("route", {"stereo", "left", "right", "mono"})}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto preset = dsp::mix_preset(*dsp::route_mode_from_string(a.str("route")));
                       return update_params(ctx, a.id(), [preset](dsp::ChainParams& c) {
                         c.mix.ll = preset.ll;
                         c.mix.lr = preset.lr;
                         c.mix.rl = preset.rl;
                         c.mix.rr = preset.rr;
                       });
                     });

  auto matrix_params = matrix_fields();
  matrix_params.insert(matrix_params.begin(), param::device_id());
  ex.register_method({"output.set_matrix",
                      "How much of the source's left and right one output plays on each of its sides: "
                      "left = ll*L + lr*R, right = rl*L + rr*R.",
                      std::move(matrix_params)},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto m = mix_from(a);
                       return update_params(ctx, a.id(), [m](dsp::ChainParams& c) {
                         c.mix.ll = m.ll;
                         c.mix.lr = m.lr;
                         c.mix.rl = m.rl;
                         c.mix.rr = m.rr;
                       });
                     });

  ex.register_method({"output.set_balance",
                      "Turns one side of an output down: -1 left only, 0 centre, 1 right only.",
                      {param::device_id(), param::number("balance", -1.0, 1.0)}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto b = static_cast<float>(a.num("balance"));
                       return update_params(ctx, a.id(), [b](dsp::ChainParams& c) { c.mix.balance = b; });
                     });

  ex.register_method({"output.set_polarity",
                      "Flips the sign of what one output plays, for a speaker wired or placed out of phase.",
                      {param::device_id(), param::boolean("inverted")}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const bool inv = a.flag("inverted");
                       return update_params(ctx, a.id(),
                                            [inv](dsp::ChainParams& c) { c.mix.inverted = inv; });
                     });

  ex.register_method({"output.solo",
                      "While any output is soloed, only the soloed ones play.",
                      {param::device_id(), param::boolean("solo")}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const bool solo = a.flag("solo");
                       return update_params(ctx, a.id(), [solo](dsp::ChainParams& c) { c.solo = solo; });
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
