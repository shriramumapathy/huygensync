// Bluetooth codecs: switching a speaker's codec (asked for by a client or by the codec governor) and what
// follows a switch. Runs on the control thread; the backend's reply arrives on its own thread and is posted
// back here.
#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

// After a switch: the output reopens with the new codec now rather than after its backoff. The old codec's
// measured delay no longer applies: the new codec's is used when one was measured before; otherwise the
// speaker is measured again when the group measures by itself, or the event says it should be.
void after_codec_change(ServerContext& ctx, const DeviceId& id, const std::string& codec) {
  Json ev{{"id", id.str()}, {"codec", codec}};
  heal_trigger(ctx, id, HealTrigger::kCodec);
  if (ctx.engine.output(id)) {
    (void)ctx.engine.retry_output(id);
    ctx.estimator.clear(id, sync::LatencySource::kAcoustic);
    ctx.estimator.clear(id, sync::LatencySource::kCached);
    seed_from_database(ctx, id);
    (void)ctx.adopt_estimate(id);
    const auto e = ctx.estimator.estimate(id);
    if (e && e->source == sync::LatencySource::kCached) {
      ev["latency_ms"] = to_ms(e->value);
    } else if (ctx.auto_calibrate && ctx.services.calibration && ctx.engine.outputs().size() >= 2 &&
               ctx.group_kind != GroupKind::kEarphones) {
      ev["job"] = submit_calibration(ctx, {id});
    } else {
      ev["measure"] = "the delay changes with the codec: measure this speaker again";
    }
  }
  if (const auto why = ctx.codec_why.find(id); ctx.codec_auto && why != ctx.codec_why.end())
    ev["reason"] = why->second;
  ctx.broadcast(make_event("codec_changed", ev));
}

}  // namespace

Json bluetooth_job_json(const device::BluetoothEvent& e) {
  const char* phase = e.phase == device::BluetoothEvent::Phase::kDone      ? "done"
                      : e.phase == device::BluetoothEvent::Phase::kFailed  ? "failed"
                      : e.phase == device::BluetoothEvent::Phase::kStarted ? "started"
                                                                           : "progress";
  return Json{{"job", "bt-" + std::to_string(e.job)},
              {"op", std::string(device::to_string(e.op))},
              {"address", e.address.str()},
              {"state", phase},
              {"message", e.message}};
}

Result<std::uint64_t> start_codec_switch(ServerContext& ctx, const DeviceId& id,
                                         const device::BluetoothDevice& d, device::Codec codec) {
  const std::string name(device::to_string(codec));
  return ctx.services.bluetooth->select_codec(
      d.address, codec, [c = &ctx, id, name, b = ctx.broadcast](const device::BluetoothEvent& e) {
        b(make_event("job", bluetooth_job_json(e)));
        if (e.phase == device::BluetoothEvent::Phase::kDone)
          c->executor->post([c, id, name] { after_codec_change(*c, id, name); });
      });
}

void tick_codecs(ServerContext& ctx, TimePoint now) {
  if (!ctx.codec_auto || !ctx.services.bluetooth) return;
  std::vector<CodecSpeaker> speakers;
  std::set<DeviceId> members;
  for (const auto& o : ctx.engine.outputs()) {
    const auto d = bluetooth_of(ctx, o.id);
    if (!d || !d->connected || d->codecs.empty()) continue;
    members.insert(o.id);
    ctx.codecs.observe(o.id, rate_health(ctx.health.window(o.id)) == Health::kPoor, now);
    speakers.push_back({o.id, d->codecs, d->codec, d->rssi ? std::optional<int>(*d->rssi) : std::nullopt,
                        ctx.codecs.struggling(o.id, now)});
  }
  const bool changed = members != ctx.codec_members;
  ctx.codec_members = members;
  ctx.codec_why.clear();
  for (const auto& p : plan_codecs(speakers, ctx.codecs.config().budget_kbps)) ctx.codec_why[p.id] = p.reason;
  bool calibrating = false;
  if (ctx.last_calibration) {
    const auto ev = ctx.jobs->last_event(*ctx.last_calibration);
    calibrating = ev && (ev->state == JobState::kQueued || ev->state == JobState::kRunning);
  }
  for (const auto& p : ctx.codecs.decide(speakers, changed, calibrating, now)) {
    const auto d = bluetooth_of(ctx, p.id);
    if (!d) continue;
    // A refused request is tried again only after min_between, like a switch that happened.
    (void)start_codec_switch(ctx, p.id, *d, p.codec);
    ctx.codecs.switched(p.id, now);
  }
}

}  // namespace huysync::api::detail
