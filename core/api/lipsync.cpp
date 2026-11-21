// Lip-sync: how late the group plays what a player hands it, told to whoever lets players act on it.
#include <algorithm>
#include <cmath>

#include "huysync/calibration/av_sync.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

constexpr Duration kReportStep = std::chrono::milliseconds(1);

}  // namespace

Duration lipsync_latency(const engine::EngineStatus& status, const engine::EngineConfig& config) {
  // A live source is written `ingest_lead` ahead of the schedule, and the schedule sounds each position
  // one group latency after ingest reaches it.
  return status.group_latency + config.ingest_lead;
}

void tick_lipsync(ServerContext& ctx) {
  const Duration now =
      std::max(Duration{0}, lipsync_latency(ctx.engine.status(), ctx.engine.config()) + ctx.lipsync_trim);
  if (ctx.lipsync) {
    const Duration change = now - *ctx.lipsync;
    if (change < kReportStep && change > -kReportStep) return;
  }
  ctx.lipsync = now;
  for (auto* r : ctx.services.latency_reporters) {
    if (r) r->report(now);
  }
}

constexpr double kMaxTrimMs = 500.0;

std::optional<std::vector<calibration::VideoSample>> read_video(const Json& v) {
  std::vector<calibration::VideoSample> out;
  for (const auto& p : v) {
    if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) return std::nullopt;
    const double t = p[0].get<double>();
    const double l = p[1].get<double>();
    if (!std::isfinite(t) || !std::isfinite(l) || t < 0 || l < 0 || l > 1e6) return std::nullopt;
    if (!out.empty() && t <= out.back().t_ms) return std::nullopt;  // frames in order
    out.push_back({t, l});
  }
  return out;
}

void register_lipsync_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"lipsync.check",
       "Measures how far the sound is from the picture, from a phone that filmed the lip-sync test page and "
       "recorded the room: when each frame was captured and how bright it was, and the loudness of what it "
       "heard. Changes nothing; trim_ms says what lipsync.set_trim would take.",
       {param::array("video", 4000).note("[[capture time ms, brightness], ...] in order"),
        param::number("audio_t0_ms", 0.0, 1e12).note("the phone's time of the first loudness value"),
        param::number("audio_step_ms", 0.25, 20.0),
        param::array("audio", 100000).note("loudness values, one per step")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const auto video = read_video(a.json("video"));
        if (!video)
          return Error{ErrorCode::kInvalidArgument, "video must be [time, brightness] pairs in time order"};
        std::vector<float> env;
        for (const auto& v : a.json("audio")) {
          if (!v.is_number() || !std::isfinite(v.get<double>()) || v.get<double>() < 0)
            return Error{ErrorCode::kInvalidArgument, "audio must be loudness values"};
          env.push_back(v.get<float>());
        }
        const auto flashes = calibration::flash_rises(*video);
        const auto clicks = calibration::click_onsets(a.num("audio_t0_ms"), a.num("audio_step_ms"), env);
        auto r = calibration::av_offset(flashes, clicks);
        if (video->size() >= 2)
          r.fps =
              static_cast<double>(video->size() - 1) * 1000.0 / (video->back().t_ms - video->front().t_ms);
        Json out{{"ok", r.ok},
                 {"offset_ms", r.offset_ms},
                 {"spread_ms", r.spread_ms},
                 {"events", r.events},
                 {"fps", r.fps},
                 {"flashes", flashes.size()},
                 {"clicks", clicks.size()},
                 {"reason", r.reason},
                 {"trim_ms", to_ms(ctx.lipsync_trim)}};
        // Sound late: players must hold the picture back by that much more, so the figure they are told
        // grows.
        if (r.ok) out["trim_ms"] = std::clamp(to_ms(ctx.lipsync_trim) + r.offset_ms, -kMaxTrimMs, kMaxTrimMs);
        return out;
      });

  ex.register_method({"lipsync.set_trim",
                      "Adds a correction to the delay players are told to hold the picture back by (from a "
                      "lip-sync check, or "
                      "by eye). Saved.",
                      {param::number("trim_ms", -kMaxTrimMs, kMaxTrimMs)}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const double ms = a.num("trim_ms");
                       if (ctx.services.config) {
                         auto saved = ctx.services.config->set(Json{{"engine", {{"lipsync_trim_ms", ms}}}});
                         if (!saved) return saved.error();
                       }
                       ctx.lipsync_trim = from_ms(ms);
                       tick_lipsync(ctx);  // the players hear of it now
                       return Json{{"trim_ms", ms}};
                     });
}

}  // namespace huysync::api::detail
