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

Status add_to_group(ServerContext& ctx, const DeviceId& id, std::optional<Duration> latency,
                    const dsp::ChainParams* params) {
  if (ctx.held_elsewhere) {
    if (const auto zone = ctx.held_elsewhere(id))
      return Error{ErrorCode::kAlreadyExists, "this output plays in zone \"" + *zone + "\""};
  }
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
  if (params) settings.params = *params;
  const Duration base = ctx.offsets.latency(id).value_or(ctx.default_latency);
  settings.downstream_latency =
      std::clamp(base + ctx.offsets.trim(id), Duration{0}, sync::kMaxDownstreamLatency);
  return ctx.engine.add_output(std::move(dev), settings);
}

void register_device_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"device.list", "Every output the daemon can play on, and the Bluetooth devices it knows.", {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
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
                   {"in_group", in_group.contains(d.id)},
                   {"known", ctx.remembered.contains(d.id.str())}};
            if (ctx.held_elsewhere) {
              if (const auto zone = ctx.held_elsewhere(d.id)) j["zone"] = *zone;
            }
            if (const auto b = battery_of(ctx, d.id)) j["battery"] = *b;
            if (d.reported_latency) j["reported_latency_ms"] = to_ms(*d.reported_latency);
            out.push_back(std::move(j));
          }
        }
        Json bt = Json::array();
        if (ctx.services.bluetooth) {
          for (const auto& d : ctx.services.bluetooth->devices()) {
            Json j{{"address", d.address.str()}, {"name", d.name},           {"paired", d.paired},
                   {"trusted", d.trusted},       {"connected", d.connected}, {"audio_sink", d.audio_sink}};
            if (d.rssi) j["rssi"] = *d.rssi;
            if (d.battery) j["battery"] = *d.battery;
            if (d.delay_report) j["delay_report_ms"] = to_ms(*d.delay_report);
            bt.push_back(std::move(j));
          }
        }
        return Json{{"outputs", out}, {"bluetooth", bt}};
      });

  ex.register_method({"device.scan",
                      "Starts or stops looking for Bluetooth devices. Returns a job.",
                      {param::boolean("on").optional().note("absent: on")}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       if (!ctx.services.bluetooth)
                         return Error{ErrorCode::kUnavailable, "Bluetooth is not available"};
                       const auto op = a.opt_flag("on").value_or(true) ? device::BluetoothOp::kScanStart
                                                                       : device::BluetoothOp::kScanStop;
                       auto job = ctx.services.bluetooth->request(
                           op, DeviceId{}, [b = ctx.broadcast](const device::BluetoothEvent& e) {
                             b(make_event("job", bt_event(e)));
                           });
                       if (!job) return job.error();
                       return Json{{"job", "bt-" + std::to_string(*job)}};
                     });

  for (auto op : kBtOps) {
    ex.register_method(
        {"device." + std::string(op),
         "Bluetooth: " + std::string(op) + " the device with this address. Returns a job.",
         {param::string("address", 17).note("AA:BB:CC:DD:EE:FF")}},
        [&ctx, op](const Args& a, const CallContext&) -> Result<Json> {
          const std::string& addr = a.str("address");
          // Validated here, before any backend sees it (finding 1).
          if (!device::is_valid_bluetooth_address(addr)) {
            return Error{ErrorCode::kInvalidArgument, "address must look like AA:BB:CC:DD:EE:FF"};
          }
          if (!ctx.services.bluetooth) return Error{ErrorCode::kUnavailable, "Bluetooth is not available"};
          auto job = ctx.services.bluetooth->request(
              bt_op(op), DeviceId{addr},
              [b = ctx.broadcast](const device::BluetoothEvent& e) { b(make_event("job", bt_event(e))); });
          if (!job) return job.error();
          return Json{{"job", "bt-" + std::to_string(*job)}};
        });
  }

  ex.register_method(
      {"device.set_codec",
       "Chooses a Bluetooth codec for one device. No backend supports it yet.",
       {param::device_id(), param::choice("codec", {"sbc", "aac", "aptx", "aptx_hd", "ldac"})}},
      [](const Args&, const CallContext&) -> Result<Json> {
        return Error{ErrorCode::kUnsupported, "codec selection needs a Bluetooth backend that supports it"};
      });
}

}  // namespace huysync::api::detail
