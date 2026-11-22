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
        seed_from_database(ctx, id);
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
                   {"name", ctx.name_of(d.id, d.name)},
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
              if (const auto why = ctx.codec_why.find(d.id); ctx.codec_auto && why != ctx.codec_why.end())
                j["codec_reason"] = why->second;  // the governor's: "weak signal: a lighter codec", ...
            }
            if (d.reported_latency) j["reported_latency_ms"] = to_ms(*d.reported_latency);
            if (ctx.names.contains(d.id.str())) j["own_name"] = d.name;  // what it calls itself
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
                             b(make_event("job", bluetooth_job_json(e)));
                           });
                       if (!job) return job.error();
                       return Json{{"job", "bt-" + std::to_string(*job)}};
                     });

  for (auto op : kBtOps) {
    ex.register_method({"device." + std::string(op),
                        "Bluetooth: " + std::string(op) + " the device with this address. Returns a job.",
                        {param::string("address", 17).note("AA:BB:CC:DD:EE:FF")}},
                       [&ctx, op](const Args& a, const CallContext&) -> Result<Json> {
                         const std::string& addr = a.str("address");
                         // Validated here, before any backend sees it (finding 1).
                         if (!device::is_valid_bluetooth_address(addr)) {
                           return Error{ErrorCode::kInvalidArgument,
                                        "address must look like AA:BB:CC:DD:EE:FF"};
                         }
                         if (!ctx.services.bluetooth)
                           return Error{ErrorCode::kUnavailable, "Bluetooth is not available"};
                         auto job = ctx.services.bluetooth->request(
                             bt_op(op), DeviceId{addr}, [b = ctx.broadcast](const device::BluetoothEvent& e) {
                               b(make_event("job", bluetooth_job_json(e)));
                             });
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
        auto job = start_codec_switch(ctx, id, *d, *codec);
        if (!job) return job.error();
        Json out{{"job", "bt-" + std::to_string(*job)}, {"codec", name}, {"changed", true}};
        if (ctx.codec_auto) {
          // The choice stands for a while; the governor may change it again when the group changes.
          ctx.codecs.switched(id, ctx.clock.now());
          out["policy"] = "auto";
        }
        return out;
      });

  ex.register_method(
      {"device.rename",
       "Gives an output the name every interface shows for it; an empty name gives it back its own. Saved in "
       "the configuration.",
       {param::device_id(), param::string("name", 64).note("empty: its own name again")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const DeviceId id = a.id();
        std::string own;
        bool found = false;
        for (auto* prov : ctx.services.providers) {
          for (const auto& d : prov->enumerate()) {
            if (d.id == id) own = d.name, found = true;
          }
        }
        if (const auto o = ctx.engine.output(id); !found && o) own = o->name, found = true;
        if (!found) return Error{ErrorCode::kNotFound, "no such output"};
        const std::string& name = a.str("name");
        if (std::any_of(name.begin(), name.end(),
                        [](char ch) { return static_cast<unsigned char>(ch) < 0x20; }))
          return Error{ErrorCode::kInvalidArgument, "a name has no control characters"};
        const bool reset = name.empty() || name == own;
        if (ctx.services.config) {
          auto saved = ctx.services.config->set(Json{{"names", {{id.str(), reset ? "" : name}}}});
          if (!saved) return saved.error();
        }
        if (reset)
          ctx.names.erase(id.str());
        else
          ctx.names[id.str()] = name;
        const std::string shown = ctx.name_of(id, own);
        ctx.broadcast(
            make_event("device_changed", Json{{"change", "renamed"}, {"id", id.str()}, {"name", shown}}));
        ctx.publish_state();
        return Json{{"id", id.str()}, {"name", shown}, {"own_name", own}};
      });
}

}  // namespace huysync::api::detail
