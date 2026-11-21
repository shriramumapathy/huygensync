// Command groups: what shapes the frequencies an output plays (crossover, role, equaliser presets, bypass,
// copy, the response curve), the group's equaliser and layout, and the list of presets.
#include "huysync/api/params.hpp"
#include "huysync/dsp/eq_presets.hpp"
#include "huysync/dsp/layout.hpp"
#include "huysync/dsp/response.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

std::vector<std::string> names_of(const std::vector<std::string_view>& v) { return {v.begin(), v.end()}; }

std::vector<std::string> preset_names() {
  std::vector<std::string> names;
  for (const auto& p : dsp::eq_presets()) names.emplace_back(p.name);
  return names;
}

void set_role(dsp::ChainParams& c, dsp::SpeakerRole role, float crossover_hz, bool with_sub) {
  const auto r = dsp::role_settings(role, crossover_hz, with_sub);
  c.mix.ll = r.mix.ll;
  c.mix.lr = r.mix.lr;
  c.mix.rl = r.mix.rl;
  c.mix.rr = r.mix.rr;
  const auto slope = c.crossover.slope_db;
  c.crossover = r.crossover;
  c.crossover.slope_db = slope;
  c.upmix = r.upmix;
}

Result<Json> set_layout(ServerContext& ctx, const Args& a) {
  const auto layout = *dsp::layout_from_string(a.str("layout"));
  const auto hz = static_cast<float>(a.opt_num("crossover_hz").value_or(dsp::kDefaultCrossoverHz));
  const auto outputs = ctx.engine.outputs();
  std::size_t sub = outputs.empty() ? 0 : outputs.size() - 1;
  if (a.has("sub") && dsp::has_sub(layout)) {
    const DeviceId want = a.id("sub");
    const auto it = std::ranges::find(outputs, want, &engine::OutputStatus::id);
    if (it == outputs.end()) return Error{ErrorCode::kNotFound, "no such output in the group"};
    sub = static_cast<std::size_t>(it - outputs.begin());
  }
  if (outputs.size() < dsp::min_outputs(layout))
    return Error{ErrorCode::kInvalidArgument, std::string(dsp::to_string(layout)) + " needs " +
                                                  std::to_string(dsp::min_outputs(layout)) +
                                                  " outputs in the group"};
  const auto roles = dsp::layout_roles(layout, outputs.size(), sub);
  Json assigned = Json::object();
  for (std::size_t i = 0; i < outputs.size(); ++i) {
    dsp::ChainParams p = outputs[i].params;
    set_role(p, roles[i], hz, dsp::has_sub(layout));
    if (auto s = ctx.engine.set_params(outputs[i].id, p); !s) return s.error();
    assigned[outputs[i].id.str()] = std::string(dsp::to_string(roles[i]));
  }
  return Json{{"layout", std::string(dsp::to_string(layout))}, {"roles", std::move(assigned)}};
}

Result<Json> set_group_eq(ServerContext& ctx, const Args& a) {
  engine::GroupEq eq = ctx.engine.group_eq();
  if (a.has("bands") && a.has("preset")) {
    return Error{ErrorCode::kInvalidArgument, "give 'bands' or 'preset', not both"};
  }
  if (a.has("bands")) {
    auto bands = eq_from_json(a.json("bands"));
    if (!bands) return bands.error();
    eq.eq = *bands;
  }
  if (const auto preset = a.opt_str("preset")) eq.eq = dsp::find_eq_preset(*preset)->settings;
  if (const auto bypass = a.opt_flag("bypass")) eq.bypass = *bypass;
  if (auto s = ctx.engine.set_group_eq(eq); !s) return s.error();
  return group_eq_to_json(ctx.engine.group_eq());
}

void register_output_frequency(CommandExecutor& ex, ServerContext& ctx) {
  auto crossover = crossover_fields();
  crossover.insert(crossover.begin(), param::device_id());
  ex.register_method({"output.set_crossover",
                      "The band one output plays: a high-pass, a low-pass, or both, Linkwitz-Riley. A member "
                      "that is left out keeps its value.",
                      std::move(crossover)},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       return update_params(ctx, a.id(), [&a](dsp::ChainParams& c) {
                         c.crossover = crossover_from(a, c.crossover);
                       });
                     });

  ex.register_method(
      {"output.set_role",
       "Makes one output the full, left, right, centre or sub speaker, or one place of surround from stereo "
       "(front_left, front_right, front_centre, rear_left, rear_right): sets its matrix, crossover and "
       "upmix. Balance and polarity stay.",
       {param::device_id(), param::choice("role", names_of(dsp::role_names())),
        param::number("crossover_hz", dsp::kMinCrossoverHz, dsp::kMaxCrossoverHz)
            .optional()
            .note("where the sub takes over; absent: 100"),
        param::boolean("with_sub")
            .optional()
            .note("a sub plays below crossover_hz, so this output is high-passed there; absent: false")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const auto role = *dsp::speaker_role_from_string(a.str("role"));
        const auto hz = static_cast<float>(a.opt_num("crossover_hz").value_or(dsp::kDefaultCrossoverHz));
        const bool with_sub = a.opt_flag("with_sub").value_or(false);
        return update_params(ctx, a.id(), [=](dsp::ChainParams& c) { set_role(c, role, hz, with_sub); });
      });

  ex.register_method({"output.set_eq_preset",
                      "Replaces one output's equaliser with a named curve (see eq.presets).",
                      {param::device_id(), param::choice("preset", preset_names())}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto* preset = dsp::find_eq_preset(a.str("preset"));
                       return update_params(ctx, a.id(),
                                            [preset](dsp::ChainParams& c) { c.eq = preset->settings; });
                     });

  ex.register_method({"output.bypass_eq",
                      "Skips one output's equaliser without losing it, to compare with and without.",
                      {param::device_id(), param::boolean("bypass")}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const bool bypass = a.flag("bypass");
                       return update_params(ctx, a.id(),
                                            [bypass](dsp::ChainParams& c) { c.eq_bypass = bypass; });
                     });

  ex.register_method({"output.copy_eq",
                      "Gives one output the equaliser of another.",
                      {param::device_id("from"), param::device_id("to")}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto from = ctx.engine.output(a.id("from"));
                       if (!from) return Error{ErrorCode::kNotFound, "no such output in the group"};
                       const dsp::EqSettings eq = from->params.eq;
                       return update_params(ctx, a.id("to"), [&eq](dsp::ChainParams& c) { c.eq = eq; });
                     });

  ex.register_method(
      {"output.response",
       "The gain over frequency of one output's crossover and equalisers (its own and the group's), as "
       "they are now: the curve to draw.",
       {param::device_id(), param::integer("points", 2, 512).optional().note("absent: 64")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const auto o = ctx.engine.output(a.id());
        if (!o) return Error{ErrorCode::kNotFound, "no such output in the group"};
        const auto points = static_cast<std::size_t>(a.has("points") ? a.integer("points") : 64);
        const auto hz = dsp::log_spaced(20.0, 20000.0, points);
        std::vector<double> db(points);
        dsp::chain_response_db(o->params, dsp::ChainConfig{}.timeline_rate, hz, db);
        return Json{{"hz", hz}, {"db", db}};
      });
}

}  // namespace

std::vector<ParamSpec> crossover_fields() {
  return {
      param::number("high_pass_hz", 0.0, dsp::kMaxCrossoverHz).optional().note("0: off; otherwise 20..20000"),
      param::number("low_pass_hz", 0.0, dsp::kMaxCrossoverHz).optional().note("0: off; otherwise 20..20000"),
      param::integer("slope_db", 24, 48).optional().note("per octave: 24 or 48")};
}

dsp::CrossoverSettings crossover_from(const Args& a, dsp::CrossoverSettings c) {
  if (const auto hp = a.opt_num("high_pass_hz")) c.high_pass_hz = static_cast<float>(*hp);
  if (const auto lp = a.opt_num("low_pass_hz")) c.low_pass_hz = static_cast<float>(*lp);
  if (a.has("slope_db")) c.slope_db = static_cast<std::uint8_t>(a.integer("slope_db"));
  return c;
}

Json crossover_to_json(const dsp::CrossoverSettings& c) {
  return Json{{"high_pass_hz", c.high_pass_hz}, {"low_pass_hz", c.low_pass_hz}, {"slope_db", c.slope_db}};
}

std::string eq_preset_name(const dsp::EqSettings& eq) {
  const auto* preset = dsp::eq_preset_of(eq);
  return preset ? std::string(preset->name) : "custom";
}

Json group_eq_to_json(const engine::GroupEq& eq) {
  return Json{{"bands", eq_to_json(eq.eq)}, {"bypass", eq.bypass}, {"preset", eq_preset_name(eq.eq)}};
}

void add_frequency(Json& j, const dsp::ChainParams& p) {
  const auto role = dsp::role_of(p.mix, p.crossover, p.upmix);
  j["crossover"] = crossover_to_json(p.crossover);
  j["role"] = role ? std::string(dsp::to_string(*role)) : "custom";
  j["eq_bypass"] = p.eq_bypass;
  j["eq_preset"] = eq_preset_name(p.eq);
}

std::string layout_name(const std::vector<engine::OutputStatus>& outputs) {
  std::vector<std::optional<dsp::SpeakerRole>> roles;
  for (const auto& o : outputs)
    roles.push_back(dsp::role_of(o.params.mix, o.params.crossover, o.params.upmix));
  const auto layout = dsp::layout_of(roles);
  return layout ? std::string(dsp::to_string(*layout)) : "custom";
}

void register_frequency_commands(CommandExecutor& ex, ServerContext& ctx) {
  register_output_frequency(ex, ctx);

  ex.register_method(
      {"group.set_eq",
       "The equaliser every output plays through, after its own: bands or a named curve, and whether it "
       "is skipped. A member that is left out keeps its value.",
       {param::array("bands", dsp::kMaxEqBands).of(eq_band_fields()).optional(),
        param::choice("preset", preset_names()).optional(), param::boolean("bypass").optional()}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> { return set_group_eq(ctx, a); });

  ex.register_method(
      {"group.set_layout",
       "Gives every output a role: stereo (all full), party (all centre), pair (left, right, ...), "
       "stereo_sub and pair_sub (one output is the sub, the others are high-passed), or surround from "
       "stereo in the group's order: 3.0 (front left, right, centre), 5.0 (and rear left, right), 3.1 and "
       "5.1 (and a sub). Surround needs that many outputs.",
       {param::choice("layout", names_of(dsp::layout_names())),
        param::number("crossover_hz", dsp::kMinCrossoverHz, dsp::kMaxCrossoverHz)
            .optional()
            .note("where the sub takes over; absent: 100"),
        param::device_id("sub").optional().note("the output that is the sub; absent: the last one")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> { return set_layout(ctx, a); });

  ex.register_method({"eq.presets", "The named equaliser curves, with their bands.", {}},
                     [](const Args&, const CallContext&) -> Result<Json> {
                       Json presets = Json::array();
                       for (const auto& p : dsp::eq_presets()) {
                         presets.push_back(Json{{"name", std::string(p.name)},
                                                {"about", std::string(p.about)},
                                                {"bands", eq_to_json(p.settings)}});
                       }
                       return Json{{"presets", std::move(presets)}};
                     });
}

}  // namespace huysync::api::detail
