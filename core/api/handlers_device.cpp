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

// "codec": what the speaker plays now, "codecs": what it can be switched to. Absent when not known.
void put_codecs(Json& j, const device::BluetoothDevice& d) {
  if (d.codec) {
    j["codec"] = *d.codec == device::Codec::kOther ? d.codec_name : std::string(device::to_string(*d.codec));
  }
  if (!d.codecs.empty()) {
    Json list = Json::array();
    for (const auto c : d.codecs) list.push_back(std::string(device::to_string(c)));
    j["codecs"] = std::move(list);
  }
}

// After a switch: the output reopens with the new codec now rather than after its backoff, and since the
// codec changes the delay, it is measured again when the group measures by itself. Control thread.
void after_codec_change(ServerContext& ctx, const DeviceId& id, const std::string& codec) {
  Json ev{{"id", id.str()}, {"codec", codec}};
  if (ctx.engine.output(id)) {
    (void)ctx.engine.retry_output(id);
    if (ctx.auto_calibrate && ctx.services.calibration && ctx.engine.outputs().size() >= 2 &&
        ctx.group_kind != GroupKind::kEarphones) {
      ev["job"] = submit_calibration(ctx, {id});
    } else {
      ev["measure"] = "the delay changes with the codec: measure this speaker again";
    }
  }
  ctx.broadcast(make_event("codec_changed", ev));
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
            if (const auto bt = bluetooth_of(ctx, d.id)) {
              if (bt->battery) j["battery"] = static_cast<int>(*bt->battery);
              put_codecs(j, *bt);
            }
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
            put_codecs(j, d);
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
       "Switches a Bluetooth speaker to another codec, one of the \"codecs\" device.list shows for it. The "
       "speaker drops out for a moment while it switches. Returns a job.",
       {param::device_id(), param::choice("codec", {"sbc", "aac", "aptx", "aptx_hd", "ldac"})}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        if (!ctx.services.bluetooth) return Error{ErrorCode::kUnavailable, "Bluetooth is not available"};
        const DeviceId id = a.id();
        const auto codec = device::codec_from_string(a.str("codec"));
        if (!codec) return Error{ErrorCode::kInvalidArgument, "unknown codec"};
        const auto d = bluetooth_of(ctx, id);
        if (!d) return Error{ErrorCode::kNotFound, "not a Bluetooth speaker"};
        if (!d->connected) return Error{ErrorCode::kUnavailable, "the speaker is not connected"};
        const std::string name(device::to_string(*codec));
        if (d->codec == codec) return Json{{"codec", name}, {"changed", false}};
        if (d->codecs.empty()) {
          return Error{ErrorCode::kUnsupported, "the audio backend offers no codec choice for this speaker"};
        }
        if (std::find(d->codecs.begin(), d->codecs.end(), *codec) == d->codecs.end()) {
          std::string offered;
          for (const auto c : d->codecs)
            offered += (offered.empty() ? "" : ", ") + std::string(device::to_string(c));
          return Error{ErrorCode::kInvalidArgument, "this speaker offers " + offered};
        }
        auto job = ctx.services.bluetooth->select_codec(
            d->address, *codec, [c = &ctx, id, name, b = ctx.broadcast](const device::BluetoothEvent& e) {
              b(make_event("job", bt_event(e)));
              if (e.phase == device::BluetoothEvent::Phase::kDone)
                c->executor->post([c, id, name] { after_codec_change(*c, id, name); });
            });
        if (!job) return job.error();
        return Json{{"job", "bt-" + std::to_string(*job)}, {"codec", name}, {"changed", true}};
      });
}

}  // namespace huysync::api::detail
