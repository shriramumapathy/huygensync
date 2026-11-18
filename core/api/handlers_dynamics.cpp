// Command groups: dynamics (the group's compressor and night mode, the source's loudness normalisation)
// and the sleep timer. Scenes are in scenes.cpp.
#include <algorithm>
#include <cmath>

#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

constexpr Duration kDefaultSleepFade = std::chrono::seconds(30);

std::vector<ParamSpec> compressor_fields() {
  return {param::boolean("enabled").optional(),
          param::number("threshold_db", -60.0, 0.0).optional(),
          param::number("ratio", 1.0, 20.0).optional(),
          param::number("knee_db", 0.0, 24.0).optional(),
          param::number("attack_ms", 0.1, 200.0).optional(),
          param::number("release_ms", 5.0, 3000.0).optional(),
          param::number("makeup_db", 0.0, 24.0).optional().note("absent: unchanged")};
}

}  // namespace

Json compressor_to_json(const dsp::CompressorSettings& c) {
  return Json{{"enabled", c.enabled},    {"threshold_db", c.threshold_db}, {"ratio", c.ratio},
              {"knee_db", c.knee_db},    {"attack_ms", c.attack_ms},       {"release_ms", c.release_ms},
              {"makeup_db", c.makeup_db}};
}

Result<dsp::CompressorSettings> compressor_from_json(const Json& j, dsp::CompressorSettings base) {
  const auto a = check(compressor_fields(), j);
  if (!a) return a.error();
  const auto f = [&](const char* k, float& v) {
    if (const auto n = a->opt_num(k)) v = static_cast<float>(*n);
  };
  if (const auto e = a->opt_flag("enabled")) base.enabled = *e;
  f("threshold_db", base.threshold_db);
  f("ratio", base.ratio);
  f("knee_db", base.knee_db);
  f("attack_ms", base.attack_ms);
  f("release_ms", base.release_ms);
  f("makeup_db", base.makeup_db);
  if (auto s = dsp::validate(base); !s) return s.error();
  return base;
}

Json loudness_to_json(const dsp::LoudnessSettings& l) {
  return Json{{"enabled", l.enabled}, {"target_lufs", l.target_lufs}};
}

Result<dsp::LoudnessSettings> loudness_from_json(const Json& j, dsp::LoudnessSettings base) {
  const std::vector<ParamSpec> fields{param::boolean("enabled").optional(),
                                      param::number("target_lufs", -40.0, -5.0).optional()};
  const auto a = check(fields, j);
  if (!a) return a.error();
  if (const auto e = a->opt_flag("enabled")) base.enabled = *e;
  if (const auto t = a->opt_num("target_lufs")) base.target_lufs = static_cast<float>(*t);
  if (auto s = dsp::validate(base); !s) return s.error();
  return base;
}

float blend_gain(float from, float to, double t) {
  t = std::clamp(t, 0.0, 1.0);
  // Equal steps in decibels sound even; near silence that has no meaning, so amplitude is used there.
  constexpr float kQuiet = 0.001F;  // -60 dB
  if (from > kQuiet && to > kQuiet) {
    return static_cast<float>(from * std::pow(static_cast<double>(to) / from, t));
  }
  return static_cast<float>(from + (to - from) * t);
}

void stop_source(ServerContext& ctx) {
  ctx.engine.set_source(nullptr);  // the ingest fades it out
  ctx.source_kind.clear();
  ctx.broadcast(make_event("source_changed", Json{{"source", ""}}));
}

void tick_sleep(ServerContext& ctx, TimePoint now) {
  if (!ctx.sleep) return;
  SleepTimer& s = *ctx.sleep;
  const TimePoint fade_from = s.at - s.fade;
  if (now < fade_from) return;
  if (!s.fading) {
    s.fading = true;
    s.volume = ctx.engine.master_gain();
  }
  if (now < s.at) {
    const double t = s.fade.count() > 0 ? to_seconds(now - fade_from) / to_seconds(s.fade) : 1.0;
    // Even steps in decibels down to 60 dB under where it was; silence comes at the end.
    (void)ctx.engine.set_master_gain(static_cast<float>(s.volume * std::pow(1e-3, t)));
    return;
  }
  // Asleep: the source stops, and the volume is back where it was for the next time.
  stop_source(ctx);
  (void)ctx.engine.set_master_gain(s.volume);
  ctx.sleep.reset();
  ctx.broadcast(make_event("sleep", Json{{"ended", true}}));
}

void register_dynamics_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"group.set_compressor",
       "The group's compressor, on every output after the equalisers. Absent members are unchanged.",
       compressor_fields()},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        auto c = compressor_from_json(a.raw(), ctx.engine.compressor());
        if (!c) return c.error();
        if (auto s = ctx.engine.set_compressor(*c); !s) return s.error();
        return compressor_to_json(*c);
      });

  ex.register_method(
      {"group.night_mode",
       "Night mode: quiet passages come up and loud ones go down, for listening at a low volume.",
       {param::boolean("on")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        dsp::CompressorSettings c = ctx.engine.compressor();
        if (a.flag("on")) {
          c = dsp::night_mode();
        } else {
          c.enabled = false;
        }
        if (auto s = ctx.engine.set_compressor(c); !s) return s.error();
        return Json{{"night", a.flag("on")}, {"compressor", compressor_to_json(c)}};
      });

  ex.register_method({"source.set_loudness",
                      "Source loudness normalisation: tracks of different loudness end at the same level.",
                      {param::boolean("enabled").optional(),
                       param::number("target_lufs", -40.0, -5.0).optional().note("absent: unchanged")}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       auto l = loudness_from_json(a.raw(), ctx.engine.status().loudness);
                       if (!l) return l.error();
                       if (auto s = ctx.engine.set_loudness(*l); !s) return s.error();
                       return loudness_to_json(*l);
                     });

  ex.register_method(
      {"source.set_mix_gain",
       "The volume of one source of the mix that plays now (source.select kind \"mix\").",
       {param::integer("index", 0, 7), param::number("gain", 0.0, Gain::kMaxLinear)}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        if (!ctx.services.sources) return Error{ErrorCode::kUnavailable, "no sources available"};
        if (ctx.source_kind != "mix") return Error{ErrorCode::kNotFound, "no mix is playing"};
        const auto index = static_cast<std::size_t>(a.integer("index"));
        if (auto s = ctx.services.sources->set_mix_gain(index, static_cast<float>(a.num("gain"))); !s)
          return s.error();
        return Json{{"index", index}, {"gain", a.num("gain")}};
      });

  ex.register_method({"source.stop", "Stops what the group plays (it fades out).", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       stop_source(ctx);
                       return Json{{"stopped", true}};
                     });

  ex.register_method(
      {"group.sleep",
       "Sleep timer: after this many minutes the volume fades out and the source stops. 0 cancels.",
       {param::number("minutes", 0.0, 720.0),
        param::number("fade_s", 0.0, 300.0).optional().note("absent: 30, or the whole time if shorter")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        if (ctx.sleep && ctx.sleep->fading) (void)ctx.engine.set_master_gain(ctx.sleep->volume);
        ctx.sleep.reset();
        const double minutes = a.num("minutes");
        if (minutes <= 0.0) return Json{{"minutes", 0}};
        const Duration total = from_seconds(minutes * 60.0);
        const Duration fade = a.has("fade_s") ? from_seconds(a.num("fade_s")) : kDefaultSleepFade;
        ctx.sleep = SleepTimer{ctx.clock.now() + total, std::min(fade, total), minutes};
        return Json{{"minutes", minutes}};
      });
}

}  // namespace huysync::api::detail
