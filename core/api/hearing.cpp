// Hearing and dialogue: clearer dialogue and mono for the whole group (group.set_voice), and a hearing
// check whose result becomes a per-output equaliser kept apart from the output's own (hearing.*,
// output.set_hearing). Profiles are stored by name in the hearing store; the bands an output plays are
// also kept with the output, so they survive the profile being overwritten.
#include "huysync/dsp/hearing.hpp"

#include <cmath>
#include <numbers>

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

constexpr Duration kToneLead =
    std::chrono::milliseconds(300);  // far enough ahead that no output has rendered it
constexpr Duration kToneRamp = std::chrono::milliseconds(25);  // raised-cosine edges: a tone, not a click

Json voice_to_json(const dsp::VoiceSettings& v) {
  return Json{{"dialogue", v.dialogue}, {"amount", v.amount}, {"mono", v.mono}};
}

// A sine at `hz` and `level_db` dBFS, `ms` long, at the timeline rate.
std::shared_ptr<const std::vector<float>> tone(double hz, double level_db, double ms) {
  const double rate = kInternalRate.as_double();
  const auto n = static_cast<std::size_t>(ms / 1000.0 * rate);
  const auto ramp = static_cast<std::size_t>(to_seconds(kToneRamp) * rate);
  const double amp = std::pow(10.0, level_db / 20.0);
  auto v = std::make_shared<std::vector<float>>(n);
  for (std::size_t i = 0; i < n; ++i) {
    double env = 1.0;
    const std::size_t edge = std::min(i, n - 1 - i);
    if (edge < ramp)
      env = 0.5 - 0.5 * std::cos(std::numbers::pi * static_cast<double>(edge) / static_cast<double>(ramp));
    (*v)[i] =
        static_cast<float>(amp * env * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate));
  }
  return v;
}

Result<std::vector<dsp::HearingPoint>> points_from(const Json& list) {
  std::vector<dsp::HearingPoint> out;
  for (const auto& p : list) {
    if (!p.is_object() || !p.contains("hz") || !p["hz"].is_number() || !p.contains("level_db") ||
        !p["level_db"].is_number() || p.size() != 2)
      return Error{ErrorCode::kInvalidArgument, "each point is {\"hz\": number, \"level_db\": number}"};
    out.push_back({p["hz"].get<double>(), p["level_db"].get<double>()});
  }
  return out;
}

}  // namespace

void register_hearing_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"group.set_voice",
       "Clearer dialogue (a presence lift on the centre, the sides lowered, by `amount` 0..1) and a mono "
       "downmix, on everything the source plays. Absent fields keep their value.",
       {param::boolean("dialogue").optional(), param::number("amount", 0.0, 1.0).optional(),
        param::boolean("mono").optional()}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        dsp::VoiceSettings v = ctx.engine.voice();
        if (const auto d = a.opt_flag("dialogue")) v.dialogue = *d;
        if (const auto n = a.opt_num("amount")) v.amount = *n;
        if (const auto m = a.opt_flag("mono")) v.mono = *m;
        if (auto s = ctx.engine.set_voice(v); !s) return s.error();
        return voice_to_json(v);
      });

  ex.register_method(
      {"hearing.tone",
       "Plays a test tone on one output, for a hearing check: one ear or both, at a level in dBFS.",
       {param::device_id(), param::number("hz", dsp::kMinHearingHz, dsp::kMaxHearingHz),
        param::number("level_db", -100.0, -6.0), param::choice("ear", {"left", "right", "both"}).optional(),
        param::number("ms", 200.0, 3000.0).optional()}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const DeviceId id = a.id();
        if (!ctx.engine.output(id)) return Error{ErrorCode::kNotFound, "no such output in the group"};
        const std::string ear = a.opt_str("ear").value_or("both");
        const std::uint8_t channels = ear == "left" ? 1 : ear == "right" ? 2 : 3;
        const double ms = a.opt_num("ms").value_or(1000.0);
        const sync::Schedule sched = ctx.engine.schedule();
        const double at =
            sched.ingest_position(ctx.clock.now()) + to_seconds(kToneLead) * kInternalRate.as_double();
        if (auto s =
                ctx.engine.schedule_probe(id, tone(a.num("hz"), a.num("level_db"), ms), at, 1.0F, channels);
            !s)
          return s.error();
        return Json{
            {"id", id.str()}, {"hz", a.num("hz")}, {"level_db", a.num("level_db")}, {"ear", ear}, {"ms", ms}};
      });

  ex.register_method(
      {"hearing.save",
       "Saves a hearing check under a name: for 3 to 8 frequencies, the quietest level heard. Returns the "
       "equaliser made from it. Not a medical test.",
       {param::string("name", 64), param::array("points", dsp::kMaxHearingPoints)}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        if (!ctx.services.hearing)
          return Error{ErrorCode::kUnavailable, "hearing profiles cannot be stored here"};
        const auto points = points_from(a.json("points"));
        if (!points) return points.error();
        const auto eq = dsp::hearing_eq(*points);
        if (!eq) return eq.error();
        Json profile{{"points", a.json("points")}, {"bands", eq_to_json(*eq)}};
        if (auto s = ctx.services.hearing->save(a.str("name"), profile); !s) return s.error();
        return Json{{"name", a.str("name")}, {"bands", profile["bands"]}};
      });

  ex.register_method({"hearing.list", "The saved hearing profiles, with their points and equalisers.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       Json out = Json::array();
                       if (!ctx.services.hearing) return Json{{"profiles", out}};
                       for (const auto& name : ctx.services.hearing->list()) {
                         auto p = ctx.services.hearing->load(name);
                         if (!p) continue;  // unreadable: left out rather than failing the list
                         Json j = *p;
                         j["name"] = name;
                         out.push_back(std::move(j));
                       }
                       return Json{{"profiles", out}};
                     });

  ex.register_method(
      {"output.set_hearing",
       "Plays one output through a saved hearing profile, or (`off`) through none. It is kept apart from the "
       "output's own equaliser.",
       {param::device_id(), param::string("profile", 64).optional(), param::boolean("off").optional()}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        dsp::EqSettings bands{};
        if (!a.opt_flag("off").value_or(false)) {
          const auto name = a.opt_str("profile");
          if (!name) return Error{ErrorCode::kInvalidArgument, "give a profile, or off"};
          if (!ctx.services.hearing)
            return Error{ErrorCode::kUnavailable, "hearing profiles cannot be stored here"};
          const auto p = ctx.services.hearing->load(*name);
          if (!p) return Error{ErrorCode::kNotFound, "no hearing profile \"" + *name + "\""};
          auto eq = eq_from_json(p->value("bands", Json::array()));
          if (!eq) return Error{ErrorCode::kCorrupt, "hearing profile is invalid: " + eq.error().message};
          bands = *eq;
        }
        return update_params(ctx, a.id(), [&](dsp::ChainParams& c) { c.hearing = bands; });
      });
}

}  // namespace huysync::api::detail
