// Command groups: output (gain, mute, solo, matrix, balance, polarity, EQ, trim, latency) and profiles.
// Crossover, roles and presets are in handlers_frequency.cpp.
#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

Json profile_from_engine(ServerContext& ctx, const std::string& name) {
  Json members = Json::array();
  float volume = 1.0F;
  for (const auto& o : ctx.engine.outputs()) {
    volume = o.params.master_gain;
    members.push_back(member_to_json(ctx, o));
  }
  return Json{{"name", name},
              {"members", members},
              {"volume", volume},
              {"group_eq", eq_to_json(ctx.engine.group_eq().eq)},
              {"latency_mode", std::string(sync::to_string(ctx.engine.status().latency_mode))}};
}

// Replaces the group with a profile. The members' devices are found and opened off the control thread
// (add_to_group_async); `done` gets the reply once the last of them has joined or failed to.
void apply_profile(ServerContext& ctx, const Json& prof, std::function<void(Result<Json>)> done) {
  ParamReader r(prof);
  const auto name = r.string("name", 64);
  const auto members = r.array("members", 32);
  const auto volume = r.number("volume", 0.0, Gain::kMaxLinear);
  const auto mode = r.choice("latency_mode", {"low", "balanced", "safe", "custom"});
  // Profiles saved before the group had an equaliser have none.
  const auto group_bands = r.array("group_eq", dsp::kMaxEqBands, false);
  if (auto s = r.finish(); !s)
    return done(Error{ErrorCode::kCorrupt, "profile is invalid: " + s.error().message});
  // Validate everything before changing anything.
  auto group_eq = eq_from_json(group_bands.value_or(Json::array()));
  if (!group_eq)
    return done(Error{ErrorCode::kCorrupt, "profile group EQ is invalid: " + group_eq.error().message});
  std::vector<MemberSettings> list;
  for (const auto& m : *members) {
    auto parsed = member_from_json(m);
    if (!parsed) return done(Error{ErrorCode::kCorrupt, "profile " + parsed.error().message});
    list.push_back(std::move(*parsed));
  }
  // Replace the group; outputs still on their way into the old one are not added.
  ++ctx.group_epoch;
  for (const auto& o : ctx.engine.outputs()) (void)ctx.engine.remove_output(o.id);
  if (*mode != "custom") (void)ctx.engine.set_latency_mode(*sync::latency_mode_from_string(*mode));
  (void)ctx.engine.set_master_gain(static_cast<float>(*volume));
  if (ctx.services.desktop_volume) ctx.services.desktop_volume->set(*volume);
  (void)ctx.engine.set_group_eq({*group_eq, false});
  // The profile says who belongs to the group: a member that is not here now joins when it appears.
  ctx.remembered.clear();
  for (std::size_t i = 0; i < list.size(); ++i) {
    ctx.remembered[list[i].id.str()] = (*members)[i];
    (void)ctx.offsets.set_trim(list[i].id, list[i].trim);
  }
  ctx.remembered_dirty = true;
  // Every member is asked for at once; the reply waits for the last answer.
  struct FanIn {
    std::size_t left = 0;
    Json missing = Json::array();
  };
  auto fan = std::make_shared<FanIn>();
  fan->left = list.size();
  auto reply = std::make_shared<std::function<void(Result<Json>)>>(std::move(done));
  const std::string loaded = *name;
  if (list.empty()) return (*reply)(Json{{"loaded", loaded}, {"missing", Json::array()}});
  for (const auto& m : list) {
    add_to_group_async(ctx, m.id, std::nullopt, m.params,
                       [fan, reply, loaded, id = m.id.str()](const Status& s) {
                         if (!s) fan->missing.push_back(id);
                         if (--fan->left == 0) (*reply)(Json{{"loaded", loaded}, {"missing", fan->missing}});
                       });
  }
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
        if (ctx.services.latencies)
          ctx.services.latencies->record(id, codec_of(ctx, id), latency, Duration{0}, "manual");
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
      [&ctx](const Args& a, const CallContext& call) -> Result<Json> {
        const std::string name = a.str("name");
        if (!ctx.services.profiles) return Error{ErrorCode::kUnavailable, "profiles are not available"};
        auto prof = ctx.services.profiles->load(name);
        if (!prof) return prof.error();
        apply_profile(ctx, *prof, [&ctx, name, respond = call.defer()](Result<Json> res) {
          if (res) ctx.broadcast(make_event("group_changed", Json{{"profile", name}}));
          respond(std::move(res));
        });
        return Json::object();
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
