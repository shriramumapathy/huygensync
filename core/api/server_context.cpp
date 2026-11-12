#include "server_context.hpp"

#include <algorithm>

#include "huysync/api/params.hpp"

namespace huysync::api::detail {

Status ServerContext::apply_latency(const DeviceId& id) {
  const Duration base = offsets.latency(id).value_or(default_latency);
  Duration total = base + offsets.trim(id);
  if (total < Duration{0}) total = Duration{0};
  if (total > sync::kMaxDownstreamLatency) total = sync::kMaxDownstreamLatency;
  return engine.set_downstream_latency(id, total);
}

Status ServerContext::adopt_estimate(const DeviceId& id) {
  const auto e = estimator.estimate(id);
  if (!e) return ok_status();
  if (auto s = offsets.set_latency(id, e->value); !s) return s;
  if (!engine.output(id)) return ok_status();
  return apply_latency(id);
}

Json ServerContext::describe(const engine::OutputStatus& o) const {
  Json j = to_json(o);
  if (const auto e = estimator.estimate(o.id)) {
    j["latency_source"] = std::string(sync::to_string(e->source));
    j["latency_confidence"] = e->confidence;
    j["latency_stddev_ms"] = to_ms(e->stddev);
  } else {
    j["latency_source"] = "default";
    j["latency_confidence"] = 0.0;
  }
  j["trim_ms"] = to_ms(offsets.trim(o.id));
  return j;
}

std::optional<DeviceId> read_device_id(ParamReader& r, std::string_view name) {
  auto s = r.string(name, 128);
  if (!s) return std::nullopt;
  const bool printable = std::all_of(s->begin(), s->end(), [](char c) { return c >= 0x20 && c <= 0x7E; });
  if (s->empty() || !printable) {
    r.reject(ErrorCode::kInvalidArgument, "'" + std::string(name) + "' must be 1..128 printable characters");
    return std::nullopt;
  }
  return DeviceId{*s};
}

Json to_json(const engine::OutputStatus& o) {
  return Json{{"id", o.id.str()},
              {"name", o.name},
              {"state", std::string(engine::to_string(o.state))},
              {"sync_error_ms", o.sync_error_ms},
              {"trim_ppm", o.trim_ppm},
              {"queued_ms", o.queued_ms},
              {"xruns", o.xruns},
              {"resyncs", o.resyncs},
              {"reconnects", o.reconnects},
              {"latency_ms", to_ms(o.downstream_latency)},
              {"rate", o.device_rate.hz()},
              {"locked", o.dll_locked},
              {"gain", o.params.gain},
              {"muted", o.params.muted},
              {"route", std::string(dsp::to_string(o.params.route))},
              {"eq", eq_to_json(o.params.eq)}};
}

Json to_json(const engine::EngineStatus& s) {
  return Json{{"running", s.running},
              {"group_latency_ms", to_ms(s.group_latency)},
              {"latency_mode", std::string(sync::to_string(s.latency_mode))},
              {"ring_fill_ms", s.ring_fill_ms},
              {"ingest_trim_ppm", s.ingest_trim_ppm},
              {"source", s.source_name},
              {"source_active", s.source_active},
              {"outputs", s.outputs}};
}

Json eq_to_json(const dsp::EqSettings& eq) {
  Json bands = Json::array();
  for (const auto& b : eq.bands) {
    if (!b.enabled) continue;
    bands.push_back(Json{{"type", std::string(dsp::to_string(b.type))},
                         {"frequency_hz", b.frequency_hz},
                         {"q", b.q},
                         {"gain_db", b.gain_db}});
  }
  return bands;
}

Result<dsp::EqSettings> eq_from_json(const Json& bands) {
  if (!bands.is_array() || bands.size() > dsp::kMaxEqBands) {
    return Error{ErrorCode::kOutOfRange, "eq must be an array of at most 10 bands"};
  }
  dsp::EqSettings eq;
  for (std::size_t i = 0; i < bands.size(); ++i) {
    ParamReader r(bands[i]);
    const auto type = r.choice("type", {"peaking", "low_shelf", "high_shelf", "low_pass", "high_pass"});
    const auto f = r.number("frequency_hz", 20.0, 20000.0);
    const auto q = r.number("q", 0.1, 20.0);
    const auto g = r.number("gain_db", -24.0, 12.0, false);
    if (auto s = r.finish(); !s) return s.error();
    eq.bands[i] = dsp::EqBand{true, *dsp::band_type_from_string(*type), static_cast<float>(*f),
                              static_cast<float>(*q), static_cast<float>(g.value_or(0.0))};
  }
  if (auto s = dsp::validate(eq); !s) return s.error();
  return eq;
}

}  // namespace huysync::api::detail
