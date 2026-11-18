// Lip-sync: how late the group plays what a player hands it, told to whoever lets players act on it.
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
  const Duration now = lipsync_latency(ctx.engine.status(), ctx.engine.config());
  if (ctx.lipsync) {
    const Duration change = now - *ctx.lipsync;
    if (change < kReportStep && change > -kReportStep) return;
  }
  ctx.lipsync = now;
  for (auto* r : ctx.services.latency_reporters) {
    if (r) r->report(now);
  }
}

}  // namespace huysync::api::detail
