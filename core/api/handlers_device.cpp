// Command groups: device, group.
#include <algorithm>
#include <set>

#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {
namespace {

const std::vector<std::string_view> kBtOps{"pair", "trust", "connect", "disconnect", "forget"};

device::BluetoothOp bt_op(std::string_view op) {
  if (op == "pair") return device::BluetoothOp::kPair;
  if (op == "trust") return device::BluetoothOp::kTrust;
  if (op == "connect") return device::BluetoothOp::kConnect;
  if (op == "disconnect") return device::BluetoothOp::kDisconnect;
  return device::BluetoothOp::kRemove;
}

Json bt_event(const device::BluetoothEvent& e) {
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

}  // namespace

Status add_to_group(ServerContext& ctx, const DeviceId& id, std::optional<Duration> latency) {
  std::unique_ptr<device::OutputDevice> dev;
  for (auto* p : ctx.services.providers) {
    for (const auto& info : p->enumerate()) {
      if (info.id == id) {
        dev = p->create(id);
        // Feed every source we have; the estimator ranks them.
        if (ctx.services.latencies) {
          if (const auto s = ctx.services.latencies->lookup(id)) {
            const auto src = (s->source == "acoustic" || s->source == "manual") ? sync::LatencySource::kCached
                             : s->source == "delay_report" ? sync::LatencySource::kDelayReport
                                                           : sync::LatencySource::kDatabase;
            ctx.estimator.set(id, src, s->value, s->stddev);
          }
        }
        if (info.reported_latency) {
          ctx.estimator.set(id, sync::LatencySource::kDelayReport, *info.reported_latency,
                            std::chrono::milliseconds(5));
        }
        break;
      }
    }
    if (dev) break;
  }
  if (!dev) return Error{ErrorCode::kNotFound, "no such output device"};
  if (latency) {
    // An explicit value from the user is a manual measurement.
    if (*latency < Duration{0} || *latency > sync::kMaxDownstreamLatency) {
      return Error{ErrorCode::kOutOfRange, "latency must be within 0..2000 ms"};
    }
    ctx.estimator.set(id, sync::LatencySource::kCached, *latency, Duration{0});
  }
  if (const auto e = ctx.estimator.estimate(id)) {
    if (auto s = ctx.offsets.set_latency(id, e->value); !s) return s;
  }
  engine::OutputSettings settings;
  const Duration base = ctx.offsets.latency(id).value_or(ctx.default_latency);
  settings.downstream_latency =
      std::clamp(base + ctx.offsets.trim(id), Duration{0}, sync::kMaxDownstreamLatency);
  return ctx.engine.add_output(std::move(dev), settings);
}

void register_device_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method("device.list", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    std::set<DeviceId> in_group;
    for (const auto& o : ctx.engine.outputs()) in_group.insert(o.id);
    Json out = Json::array();
    for (auto* prov : ctx.services.providers) {
      for (const auto& d : prov->enumerate()) {
        Json rates = Json::array();
        for (auto rate : d.rates) rates.push_back(rate);
        Json j{{"id", d.id.str()},
               {"name", d.name},
               {"kind", std::string(device::to_string(d.kind))},
               {"backend", std::string(prov->name())},
               {"rates", rates},
               {"in_group", in_group.contains(d.id)}};
        if (d.reported_latency) j["reported_latency_ms"] = to_ms(*d.reported_latency);
        out.push_back(std::move(j));
      }
    }
    Json bt = Json::array();
    if (ctx.services.bluetooth) {
      for (const auto& d : ctx.services.bluetooth->devices()) {
        Json j{{"address", d.address.str()},
               {"name", d.name},
               {"paired", d.paired},
               {"trusted", d.trusted},
               {"connected", d.connected}};
        if (d.delay_report) j["delay_report_ms"] = to_ms(*d.delay_report);
        bt.push_back(std::move(j));
      }
    }
    return Json{{"outputs", out}, {"bluetooth", bt}};
  });

  ex.register_method("device.scan", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto on = r.boolean("on", false);
    if (auto s = r.finish(); !s) return s.error();
    if (!ctx.services.bluetooth) return Error{ErrorCode::kUnavailable, "Bluetooth is not available"};
    const auto op = on.value_or(true) ? device::BluetoothOp::kScanStart : device::BluetoothOp::kScanStop;
    auto job = ctx.services.bluetooth->request(
        op, DeviceId{},
        [b = ctx.broadcast](const device::BluetoothEvent& e) { b(make_event("job", bt_event(e))); });
    if (!job) return job.error();
    return Json{{"job", "bt-" + std::to_string(*job)}};
  });

  for (auto op : kBtOps) {
    ex.register_method(
        "device." + std::string(op), [&ctx, op](const Json& p, const CallContext&) -> Result<Json> {
          ParamReader r(p);
          const auto addr = r.string("address", 17);
          if (auto s = r.finish(); !s) return s.error();
          // Validated here, before any backend sees it (finding 1).
          if (!device::is_valid_bluetooth_address(*addr)) {
            return Error{ErrorCode::kInvalidArgument, "address must look like AA:BB:CC:DD:EE:FF"};
          }
          if (!ctx.services.bluetooth) return Error{ErrorCode::kUnavailable, "Bluetooth is not available"};
          auto job = ctx.services.bluetooth->request(
              bt_op(op), DeviceId{*addr},
              [b = ctx.broadcast](const device::BluetoothEvent& e) { b(make_event("job", bt_event(e))); });
          if (!job) return job.error();
          return Json{{"job", "bt-" + std::to_string(*job)}};
        });
  }

  ex.register_method("device.set_codec", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto id = read_device_id(r);
    const auto codec = r.choice("codec", {"sbc", "aac", "aptx", "aptx_hd", "ldac"});
    if (auto s = r.finish(); !s) return s.error();
    (void)ctx;
    return Error{ErrorCode::kUnsupported, "codec selection needs a Bluetooth backend that supports it"};
  });
}

void register_group_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method("group.list", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    Json members = Json::array();
    for (const auto& o : ctx.engine.outputs()) members.push_back(ctx.describe(o));
    return Json{{"members", members}, {"engine", to_json(ctx.engine.status())}};
  });

  ex.register_method("group.add", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto id = read_device_id(r);
    const auto latency = r.number("latency_ms", 0.0, to_ms(sync::kMaxDownstreamLatency), false);
    if (auto s = r.finish(); !s) return s.error();
    std::optional<Duration> l;
    if (latency) l = from_ms(*latency);
    if (auto s = add_to_group(ctx, *id, l); !s) return s.error();
    ctx.broadcast(make_event("group_changed", Json{{"added", id->str()}}));
    return ctx.describe(*ctx.engine.output(*id));
  });

  ex.register_method("group.remove", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto id = read_device_id(r);
    if (auto s = r.finish(); !s) return s.error();
    if (auto s = ctx.engine.remove_output(*id); !s) return s.error();
    ctx.broadcast(make_event("group_changed", Json{{"removed", id->str()}}));
    return Json{{"removed", id->str()}};
  });

  ex.register_method("group.set_volume", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto gain = r.number("gain", 0.0, Gain::kMaxLinear);
    if (auto s = r.finish(); !s) return s.error();
    if (auto s = ctx.engine.set_master_gain(static_cast<float>(*gain)); !s) return s.error();
    return Json{{"gain", *gain}};
  });
}

}  // namespace huysync::api::detail
