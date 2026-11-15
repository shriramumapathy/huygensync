// Scenes: named snapshots of how the group sounds (each output's settings, the volume, the group's
// equaliser, compressor and loudness), switched with a crossfade, by hand or at a time of day. A scene
// does not change who is in the group; profiles do that.
#include <algorithm>
#include <charconv>

#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

constexpr double kDefaultCrossfadeMs = 2000.0;
constexpr Duration kScheduledCrossfade = std::chrono::seconds(3);

struct Scene {
  std::string name;
  std::vector<MemberSettings> members;
  float volume = 1.0F;
  dsp::EqSettings group_eq{};
  std::optional<dsp::CompressorSettings> compressor;
  std::optional<dsp::LoudnessSettings> loudness;
};

// "HH:MM" -> minute of the day.
std::optional<int> parse_time(std::string_view s) {
  if (s.size() != 5 || s[2] != ':') return std::nullopt;
  int h = 0;
  int m = 0;
  if (std::from_chars(s.data(), s.data() + 2, h).ec != std::errc{} ||
      std::from_chars(s.data() + 3, s.data() + 5, m).ec != std::errc{})
    return std::nullopt;
  if (h < 0 || h > 23 || m < 0 || m > 59) return std::nullopt;
  return h * 60 + m;
}

std::string time_text(int minute) {
  const auto two = [](int v) {
    return std::string(1, static_cast<char>('0' + v / 10)) + static_cast<char>('0' + v % 10);
  };
  return two(minute / 60 % 24) + ":" + two(minute % 60);
}

Json scene_from_engine(ServerContext& ctx, const std::string& name) {
  Json members = Json::array();
  for (const auto& o : ctx.engine.outputs()) members.push_back(member_to_json(ctx, o));
  return Json{{"name", name},
              {"members", members},
              {"volume", ctx.engine.master_gain()},
              {"group_eq", eq_to_json(ctx.engine.group_eq().eq)},
              {"compressor", compressor_to_json(ctx.engine.compressor())},
              {"loudness", loudness_to_json(ctx.engine.status().loudness)}};
}

Result<Scene> parse_scene(const Json& j) {
  ParamReader r(j);
  const auto name = r.string("name", 64);
  const auto members = r.array("members", 32);
  const auto volume = r.number("volume", 0.0, Gain::kMaxLinear);
  const auto group_eq = r.array("group_eq", dsp::kMaxEqBands, false);
  const auto compressor = r.object("compressor", false);
  const auto loudness = r.object("loudness", false);
  (void)r.string("at", 5, false);
  (void)r.string("latency_mode", 16,
                 false);  // a profile used as a scene: membership and mode are not a scene's
  if (auto s = r.finish(); !s) return Error{ErrorCode::kCorrupt, "scene is invalid: " + s.error().message};
  Scene sc;
  sc.name = *name;
  sc.volume = static_cast<float>(*volume);
  for (const auto& m : *members) {
    auto parsed = member_from_json(m);
    if (!parsed) return Error{ErrorCode::kCorrupt, "scene " + parsed.error().message};
    sc.members.push_back(std::move(*parsed));
  }
  auto eq = eq_from_json(group_eq.value_or(Json::array()));
  if (!eq) return Error{ErrorCode::kCorrupt, "scene group EQ is invalid: " + eq.error().message};
  sc.group_eq = *eq;
  if (compressor) {
    auto c = compressor_from_json(*compressor, {});
    if (!c) return Error{ErrorCode::kCorrupt, "scene compressor is invalid: " + c.error().message};
    sc.compressor = *c;
  }
  if (loudness) {
    auto l = loudness_from_json(*loudness, {});
    if (!l) return Error{ErrorCode::kCorrupt, "scene loudness is invalid: " + l.error().message};
    sc.loudness = *l;
  }
  return sc;
}

void step(ServerContext& ctx, const SceneTransition& tr, double t) {
  const auto lerp = [t](float a, float b) { return static_cast<float>(a + (b - a) * t); };
  for (const auto& o : tr.outputs) {
    const auto now = ctx.engine.output(o.id);
    if (!now) continue;  // left the group meanwhile
    dsp::ChainParams p = o.to;
    p.solo = now->params.solo;
    p.gain = blend_gain(o.from.muted ? 0.0F : o.from.gain, o.to.muted ? 0.0F : o.to.gain, t);
    p.muted = false;
    p.mix.ll = lerp(o.from.mix.ll, o.to.mix.ll);
    p.mix.lr = lerp(o.from.mix.lr, o.to.mix.lr);
    p.mix.rl = lerp(o.from.mix.rl, o.to.mix.rl);
    p.mix.rr = lerp(o.from.mix.rr, o.to.mix.rr);
    p.mix.balance = lerp(o.from.mix.balance, o.to.mix.balance);
    p.mix.inverted = o.from.mix.inverted;  // a polarity flip is made once, at the end
    (void)ctx.engine.set_params(o.id, p);
  }
  (void)ctx.engine.set_master_gain(blend_gain(tr.volume_from, tr.volume_to, t));
}

// Everything exactly as stored.
void finish(ServerContext& ctx, const SceneTransition& tr) {
  for (const auto& o : tr.outputs) {
    const auto now = ctx.engine.output(o.id);
    if (!now) continue;
    dsp::ChainParams p = o.to;
    p.solo = now->params.solo;
    (void)ctx.engine.set_params(o.id, p);
  }
  (void)ctx.engine.set_master_gain(tr.volume_to);
  ctx.broadcast(make_event("scene", Json{{"name", tr.name}, {"done", true}}));
}

// Starts the crossfade to `sc`; returns the members that are not in the group.
Json apply_scene(ServerContext& ctx, const Scene& sc, Duration crossfade) {
  if (ctx.transition) finish(ctx, *ctx.transition);  // a new scene starts from where the last one ends
  ctx.transition.reset();
  (void)ctx.engine.set_group_eq({sc.group_eq, false});
  if (sc.compressor) (void)ctx.engine.set_compressor(*sc.compressor);
  if (sc.loudness) (void)ctx.engine.set_loudness(*sc.loudness);
  SceneTransition tr;
  tr.name = sc.name;
  tr.start = ctx.clock.now();
  tr.length = crossfade;
  tr.volume_from = ctx.engine.master_gain();
  tr.volume_to = sc.volume;
  Json missing = Json::array();
  for (const auto& m : sc.members) {
    const auto o = ctx.engine.output(m.id);
    if (!o) {
      missing.push_back(m.id.str());
      continue;
    }
    if (ctx.offsets.trim(m.id) != m.trim) {
      (void)ctx.offsets.set_trim(m.id, m.trim);
      (void)ctx.apply_latency(m.id);
    }
    tr.outputs.push_back({m.id, o->params, m.params, m.trim});
  }
  ctx.scene = sc.name;
  ctx.broadcast(make_event("scene", Json{{"name", sc.name}, {"crossfade_ms", to_ms(crossfade)}}));
  if (crossfade <= Duration{0}) {
    finish(ctx, tr);
  } else {
    ctx.transition = std::move(tr);
  }
  return missing;
}

Result<Json> load_and_apply(ServerContext& ctx, const std::string& name, Duration crossfade) {
  if (!ctx.services.scenes) return Error{ErrorCode::kUnavailable, "scenes are not available"};
  auto j = ctx.services.scenes->load(name);
  if (!j) return j.error();
  auto sc = parse_scene(*j);
  if (!sc) return sc.error();
  return Json{
      {"scene", name}, {"crossfade_ms", to_ms(crossfade)}, {"missing", apply_scene(ctx, *sc, crossfade)}};
}

}  // namespace

void load_scene_times(ServerContext& ctx) {
  if (ctx.services.wall) ctx.last_minute = util::local_minute_of_day(*ctx.services.wall);
  if (!ctx.services.scenes) return;
  for (const auto& name : ctx.services.scenes->list()) {
    const auto j = ctx.services.scenes->load(name);
    if (!j || !j->contains("at") || !(*j)["at"].is_string()) continue;
    if (const auto m = parse_time((*j)["at"].get<std::string>())) ctx.scene_times[name] = *m;
  }
}

void tick_scenes(ServerContext& ctx, TimePoint now) {
  if (ctx.transition) {
    const SceneTransition& tr = *ctx.transition;
    const double t = to_seconds(now - tr.start) / to_seconds(tr.length);
    if (t >= 1.0) {
      const SceneTransition done = std::move(*ctx.transition);
      ctx.transition.reset();
      finish(ctx, done);
    } else {
      step(ctx, tr, t);
    }
  }
  if (!ctx.services.wall) return;
  const int minute = util::local_minute_of_day(*ctx.services.wall);
  if (minute == ctx.last_minute) return;
  const bool first = ctx.last_minute < 0;
  ctx.last_minute = minute;
  if (first) return;  // the minute the daemon started in has begun already
  for (const auto& [name, at] : ctx.scene_times) {
    if (at == minute) (void)load_and_apply(ctx, name, kScheduledCrossfade);
  }
}

void register_scene_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"scene.save",
       "Saves how the group sounds now as a scene: each output's settings, the volume, the group's "
       "equaliser, compressor and loudness. A time it had is kept.",
       {param::string("name", 64)}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        if (!ctx.services.scenes) return Error{ErrorCode::kUnavailable, "scenes are not available"};
        const std::string& name = a.str("name");
        Json sc = scene_from_engine(ctx, name);
        if (const auto old = ctx.services.scenes->load(name); old && old->contains("at"))
          sc["at"] = (*old)["at"];
        if (auto s = ctx.services.scenes->save(name, sc); !s) return s.error();
        return Json{{"saved", name}};
      });

  ex.register_method(
      {"scene.apply",
       "Crossfades to a saved scene. Outputs of the scene that are not in the group are listed "
       "as missing; outputs of the group that are not in the scene keep their settings.",
       {param::string("name", 64),
        param::number("crossfade_ms", 0.0, 30000.0).optional().note("absent: 2000")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        return load_and_apply(ctx, a.str("name"),
                              from_ms(a.opt_num("crossfade_ms").value_or(kDefaultCrossfadeMs)));
      });

  ex.register_method(
      {"scene.list", "The saved scenes, with the time of day each is applied at, if any.", {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
        if (!ctx.services.scenes) return Error{ErrorCode::kUnavailable, "scenes are not available"};
        Json list = Json::array();
        for (const auto& n : ctx.services.scenes->list()) {
          Json e{{"name", n}};
          if (const auto it = ctx.scene_times.find(n); it != ctx.scene_times.end()) {
            e["at"] = time_text(it->second);
          }
          list.push_back(std::move(e));
        }
        return Json{{"scenes", list}, {"current", ctx.scene}, {"crossfading", ctx.transition.has_value()}};
      });

  ex.register_method(
      {"scene.schedule",
       "Applies a scene every day at a local time (HH:MM), with a 3 s crossfade. An empty time clears it.",
       {param::string("name", 64), param::string("at", 5).note("HH:MM, or empty")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        if (!ctx.services.scenes) return Error{ErrorCode::kUnavailable, "scenes are not available"};
        if (!ctx.services.wall)
          return Error{ErrorCode::kUnavailable, "this daemon has no clock for times of day"};
        const std::string& name = a.str("name");
        const std::string& at = a.str("at");
        const auto minute = parse_time(at);
        if (!at.empty() && !minute)
          return Error{ErrorCode::kInvalidArgument, "at must be HH:MM, 00:00 to 23:59"};
        auto sc = ctx.services.scenes->load(name);
        if (!sc) return sc.error();
        if (at.empty()) {
          sc->erase("at");
          ctx.scene_times.erase(name);
        } else {
          (*sc)["at"] = at;
          ctx.scene_times[name] = *minute;
        }
        if (auto s = ctx.services.scenes->save(name, *sc); !s) return s.error();
        return Json{{"scene", name}, {"at", at}};
      });
}

}  // namespace huysync::api::detail
