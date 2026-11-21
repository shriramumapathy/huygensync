// Self-healing sync (P23): while music plays, an output is checked with a quiet sweep under it when
// something may have moved its timing, and once every twenty minutes. A trusted result corrects the
// output's latency a little at a time; anything else changes nothing and says why. See api::SelfHeal.
#include <chrono>
#include <cmath>

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

constexpr std::uint64_t kXrunBurst = 3;                     // this many dropouts ...
constexpr Duration kXrunWindow = std::chrono::seconds(10);  // ... within this long
constexpr double kSettledMs = 0.5;  // how near its target an output must play to be checked

bool calibrating(const ServerContext& ctx) {
  if (!ctx.last_calibration) return false;
  const auto ev = ctx.jobs->last_event(*ctx.last_calibration);
  return ev && (ev->state == JobState::kQueued || ev->state == JobState::kRunning);
}

void finish(ServerContext& ctx, const DeviceId& id, const Result<Json>& report) {
  ctx.heal.finished();
  ctx.heal_listening.reset();
  Json ev{{"listening", false}, {"id", id.str()}};
  if (!report) {
    ev["reason"] = report.error().describe();
  } else {
    Json row = report->value("devices", Json::array()).empty() ? Json::object() : (*report)["devices"][0];
    // The sweep hears where the output plays; the engine knows how far that is from where it wants it
    // (its controller leaves a fraction of a millisecond). Only the rest is an error in its latency.
    if (const auto o = ctx.engine.output(id); o && row.contains("error_ms"))
      row["error_ms"] = row["error_ms"].get<double>() - o->sync_error_ms;
    const auto verdict = ctx.heal.judge(row);
    ev["reason"] = verdict.reason;
    if (row.value("ok", false)) ev["error_ms"] = row.value("error_ms", 0.0);
    const auto e = ctx.estimator.estimate(id);
    if (verdict.correct_ms && e && ctx.engine.output(id)) {
      // The measured error is against latency + trim; the correction moves the latency.
      const Duration base = e->value + from_ms(*verdict.correct_ms);
      const Duration stddev = from_ms(row.value("spread_ms", 0.0) / 2.0);
      if (base >= Duration{0} && base <= sync::kMaxDownstreamLatency) {
        ctx.estimator.set(id, sync::LatencySource::kAcoustic, base, stddev);
        if (ctx.services.latencies)
          ctx.services.latencies->record(id, codec_of(ctx, id), base, stddev, "acoustic");
        (void)ctx.adopt_estimate(id);
        ev["corrected_ms"] = *verdict.correct_ms;
      }
    }
  }
  ctx.heal_last = ev;
  ctx.broadcast(make_event("self_heal", ev));
}

void watch_dropouts(ServerContext& ctx, TimePoint now) {
  for (const auto& o : ctx.engine.outputs()) {
    auto [it, fresh] = ctx.heal_xruns.try_emplace(o.id, ServerContext::XrunWindow{o.xruns, now});
    auto& w = it->second;
    if (fresh) continue;
    if (o.xruns - w.at_start >= kXrunBurst) {
      heal_trigger(ctx, o.id, HealTrigger::kUnderruns);
      w = {o.xruns, now};
    } else if (now - w.start >= kXrunWindow) {
      w = {o.xruns, now};
    }
  }
  std::erase_if(ctx.heal_xruns, [&](const auto& kv) { return !ctx.engine.output(kv.first); });
}

}  // namespace

void heal_trigger(ServerContext& ctx, const DeviceId& id, HealTrigger why) {
  if (ctx.heal_enabled) ctx.heal.trigger(id, why, ctx.clock.now());
}

void tick_self_heal(ServerContext& ctx, TimePoint now) {
  if (!ctx.heal_enabled || !ctx.services.calibration || ctx.group_kind == GroupKind::kEarphones) return;
  watch_dropouts(ctx, now);
  if (ctx.heal.checking() || calibrating(ctx)) return;
  // Only outputs that are playing where the engine wants them are worth checking: one still starting, or
  // still taking in the last correction, would be measured on the move (and corrected twice).
  std::vector<DeviceId> playing;
  for (const auto& o : ctx.engine.outputs()) {
    if (o.state == engine::OutputState::kLocked && std::abs(o.sync_error_ms) < kSettledMs)
      playing.push_back(o.id);
  }
  const auto due = ctx.heal.due(now, playing);
  if (!due) return;
  ctx.heal.started(due->id, now);
  ctx.heal_listening = due->id;
  ctx.broadcast(
      make_event("self_heal", Json{{"listening", true}, {"id", due->id.str()}, {"why", due->reason}}));
  auto* cal = ctx.services.calibration;
  auto* c = &ctx;
  (void)ctx.jobs->submit("check", [cal, c, id = due->id](JobContext& job) -> Result<Json> {
    auto report = cal->check(job, id);
    c->executor->post([c, id, report] { finish(*c, id, report); });
    return report;
  });
}

}  // namespace huysync::api::detail
