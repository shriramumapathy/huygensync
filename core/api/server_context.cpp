#include "server_context.hpp"

#include <algorithm>
#include <cmath>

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

std::string ServerContext::name_of(const DeviceId& id, const std::string& own) const {
  const auto it = names.find(id.str());
  return it == names.end() ? own : it->second;
}

Json ServerContext::describe(const engine::OutputStatus& o) const {
  Json j = to_json(o);
  j["name"] = name_of(o.id, o.name);
  if (const auto e = estimator.estimate(o.id)) {
    j["latency_source"] = std::string(sync::to_string(e->source));
    j["latency_confidence"] = e->confidence;
    j["latency_stddev_ms"] = to_ms(e->stddev);
  } else {
    j["latency_source"] = "default";
    j["latency_confidence"] = 0.0;
  }
  j["trim_ms"] = to_ms(offsets.trim(o.id));
  const HealthWindow w = health.window(o.id);
  j["health"] = Json{{"rating", std::string(to_string(rate_health(w)))},
                     {"xruns", w.xruns},
                     {"resyncs", w.resyncs},
                     {"reconnects", w.reconnects}};
  if (const auto b = battery_of(*this, o.id)) {
    j["battery"] = *b;
    j["battery_level"] = std::string(to_string(battery.level(o.id)));
    if (const auto left = battery.time_left(o.id))
      j["battery_minutes_left"] = std::floor(to_seconds(*left) / 60.0);
  }
  return j;
}

Json ServerContext::group_summary() const {
  std::vector<MemberSync> members;
  for (const auto& o : engine.outputs()) {
    MemberSync m;
    m.playing = o.state == engine::OutputState::kLocked || o.state == engine::OutputState::kDegraded;
    m.sync_error_ms = o.sync_error_ms;
    const auto e = estimator.estimate(o.id);
    m.basis = e ? basis_from_latency_source(sync::to_string(e->source)) : SyncBasis::kAssumed;
    members.push_back(m);
  }
  const SyncLevel level = sync_level(members);
  return Json{{"kind", std::string(to_string(group_kind))},
              {"auto_calibrate", auto_calibrate},
              {"auto_join", auto_join},
              {"codec_policy", codec_auto ? "auto" : "fixed"},
              {"start_source", start_source},
              {"self_heal", heal_json()},
              {"voice",
               {{"dialogue", engine.voice().dialogue},
                {"amount", engine.voice().amount},
                {"mono", engine.voice().mono}}},
              {"sleep_remaining_s", sleep ? std::max(0.0, to_seconds(sleep->at - clock.now())) : 0.0},
              {"sync",
               {{"verdict", std::string(to_string(level.verdict))},
                {"skew_ms", level.skew_ms},
                {"playing", level.playing},
                {"members", level.members},
                {"basis", std::string(to_string(level.basis))},
                {"target_ms", kSkewTargetMs}}}};
}

Json ServerContext::heal_json() const {
  // No nulls: the state travels as merge patches, where null means "removed".
  Json j{{"enabled", heal_enabled}};
  if (heal_listening) j["listening"] = heal_listening->str();
  if (heal_last) j["last"] = *heal_last;
  return j;
}

void ServerContext::adopt_group_config(const Json& group) {
  if (!group.is_object()) return;
  if (const auto k = group.find("kind"); k != group.end() && k->is_string()) {
    if (const auto kind = group_kind_from_string(k->get<std::string>())) group_kind = *kind;
  }
  if (const auto a = group.find("auto_calibrate"); a != group.end() && a->is_boolean()) {
    auto_calibrate = a->get<bool>();
  }
  if (const auto j = group.find("auto_join"); j != group.end() && j->is_boolean()) auto_join = j->get<bool>();
  if (const auto h = group.find("self_heal"); h != group.end() && h->is_boolean())
    heal_enabled = h->get<bool>();
  BatteryThresholds t = battery.thresholds();
  for (auto [key, field] : {std::pair{"battery_warn", &t.warn}, std::pair{"battery_low", &t.low},
                            std::pair{"battery_leave", &t.leave}, std::pair{"battery_rejoin", &t.rejoin}}) {
    if (const auto v = group.find(key); v != group.end() && v->is_number_integer()) *field = v->get<int>();
  }
  if (validate(t)) battery.set_thresholds(t);  // the config service validated them; an odd patch is ignored
  if (const auto s = group.find("start_source"); s != group.end() && s->is_string())
    start_source = s->get<std::string>();
  if (const auto c = group.find("codec_policy"); c != group.end() && c->is_string()) {
    codec_auto = c->get<std::string>() == "auto";
    codec_members.clear();  // switched on: the governor looks at the group afresh on its next tick
  }
}

Json ServerContext::calibrate_after_add(const DeviceId& added, bool explicit_latency) {
  auto skipped = [](const char* why) { return Json{{"skipped", why}}; };
  if (!auto_calibrate) return skipped("automatic calibration is off");
  if (!services.calibration) return skipped("calibration is not available");
  if (group_kind == GroupKind::kEarphones)
    return skipped("an earphones group is not measured with the microphone");
  if (explicit_latency) return skipped("a latency was given");
  const auto e = estimator.estimate(added);
  if (e && basis_from_latency_source(sync::to_string(e->source)) == SyncBasis::kMeasured)
    return skipped("this output has a measured latency");
  if (engine.outputs().size() < 2) return skipped("a single output has nothing to be in sync with");
  // A run that has not started yet measures whoever is in the group when it starts: one is enough.
  if (auto_job) {
    const auto ev = jobs->last_event(*auto_job);
    if (ev && ev->state == JobState::kQueued) return Json{{"job", *auto_job}};
  }
  auto_job = submit_calibration(*this, {});
  return Json{{"job", *auto_job}};
}

Result<Json> update_params(ServerContext& ctx, const DeviceId& id,
                           const std::function<void(dsp::ChainParams&)>& f) {
  const auto o = ctx.engine.output(id);
  if (!o) return Error{ErrorCode::kNotFound, "no such output in the group"};
  dsp::ChainParams p = o->params;
  f(p);
  if (auto s = ctx.engine.set_params(id, p); !s) return s.error();
  return ctx.describe(*ctx.engine.output(id));
}

Json to_json(const engine::OutputStatus& o) {
  Json j{{"id", o.id.str()},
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
         {"solo", o.params.solo},
         {"eq", eq_to_json(o.params.eq)},
         {"hearing", eq_to_json(o.params.hearing)},
         {"meter",
          {{"peak_db", {dsp::to_dbfs(o.meter.peak[0]), dsp::to_dbfs(o.meter.peak[1])}},
           {"rms_db", {dsp::to_dbfs(o.meter.rms[0]), dsp::to_dbfs(o.meter.rms[1])}},
           {"limiter_db", dsp::to_dbfs(o.meter.limiter_gain)},
           {"compressor_db", dsp::to_dbfs(o.meter.compressor_gain)}}}};
  add_mix(j, o.params.mix);
  add_frequency(j, o.params);
  return j;
}

std::string route_name(const dsp::MixSettings& mix) {
  const auto r = dsp::route_of(mix);
  return r ? std::string(dsp::to_string(*r)) : "custom";
}

Json matrix_to_json(const dsp::MixSettings& mix) {
  return Json{{"ll", mix.ll}, {"lr", mix.lr}, {"rl", mix.rl}, {"rr", mix.rr}};
}

std::vector<ParamSpec> matrix_fields() {
  const auto c = [](const char* name) {
    return param::number(name, -dsp::kMaxMixCoefficient, dsp::kMaxMixCoefficient);
  };
  return {c("ll"), c("lr"), c("rl"), c("rr")};
}

void add_mix(Json& j, const dsp::MixSettings& mix) {
  j["route"] = route_name(mix);
  j["matrix"] = matrix_to_json(mix);
  j["balance"] = mix.balance;
  j["inverted"] = mix.inverted;
}

Json to_json(const engine::EngineStatus& s) {
  return Json{{"running", s.running},
              {"group_latency_ms", to_ms(s.group_latency)},
              {"latency_mode", std::string(sync::to_string(s.latency_mode))},
              {"ring_fill_ms", s.ring_fill_ms},
              {"ingest_trim_ppm", s.ingest_trim_ppm},
              {"source", s.source_name},
              {"source_active", s.source_active},
              {"loudness", loudness_to_json(s.loudness)},
              {"loudness_lufs", s.loudness_lufs},
              {"loudness_gain_db", s.loudness_gain_db},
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

std::vector<ParamSpec> eq_band_fields() {
  return {param::choice("type", {"peaking", "low_shelf", "high_shelf", "low_pass", "high_pass"}),
          param::number("frequency_hz", 20.0, 20000.0), param::number("q", 0.1, 20.0),
          param::number("gain_db", -24.0, 12.0).optional().note("absent: 0; ignored by the pass filters")};
}

Result<dsp::EqSettings> eq_from_json(const Json& bands) {
  if (!bands.is_array() || bands.size() > dsp::kMaxEqBands) {
    return Error{ErrorCode::kOutOfRange, "eq must be an array of at most 10 bands"};
  }
  const auto fields = eq_band_fields();
  dsp::EqSettings eq;
  for (std::size_t i = 0; i < bands.size(); ++i) {
    const auto band = check(fields, bands[i]);
    if (!band) return band.error();
    eq.bands[i] = dsp::EqBand{
        true, *dsp::band_type_from_string(band->str("type")), static_cast<float>(band->num("frequency_hz")),
        static_cast<float>(band->num("q")), static_cast<float>(band->opt_num("gain_db").value_or(0.0))};
  }
  if (auto s = dsp::validate(eq); !s) return s.error();
  return eq;
}

}  // namespace huysync::api::detail
