// Command groups: engine, source, telemetry.
#include "huysync/api/params.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {

void register_engine_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method("engine.status", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    Json j = to_json(ctx.engine.status());
    j["protocol"] = kProtocolVersion;
    j["group"] = ctx.group_summary();
    return j;
  });

  ex.register_method("engine.set_latency_mode", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto mode = r.choice("mode", {"low", "balanced", "safe", "custom"});
    const auto ms = r.number("ms", 0.0, to_ms(sync::kMaxGroupLatency), false);
    if (auto s = r.finish(); !s) return s.error();
    const auto m = *sync::latency_mode_from_string(*mode);
    if (m == sync::LatencyMode::kCustom && !ms)
      return Error{ErrorCode::kInvalidArgument, "custom mode needs 'ms'"};
    if (m != sync::LatencyMode::kCustom && ms)
      return Error{ErrorCode::kInvalidArgument, "'ms' is only for custom"};
    std::optional<Duration> custom;
    if (ms) custom = from_ms(*ms);
    if (auto s = ctx.engine.set_latency_mode(m, custom); !s) return s.error();
    return Json{{"group_latency_ms", to_ms(ctx.engine.status().group_latency)}};
  });

  ex.register_method("engine.set_resampler_quality",
                     [&ctx](const Json& p, const CallContext&) -> Result<Json> {
                       ParamReader r(p);
                       const auto q = r.choice("quality", {"fast", "balanced", "best"});
                       if (auto s = r.finish(); !s) return s.error();
                       ctx.engine.set_resampler_quality(*dsp::resampler_quality_from_string(*q));
                       return Json{{"quality", *q}, {"applies_to", "outputs added from now on"}};
                     });

  ex.register_method("engine.shutdown", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    if (!ctx.services.on_shutdown) return Error{ErrorCode::kUnavailable, "shutdown is not available here"};
    // Reply first; the owner stops the server after this command returns.
    ctx.executor->post(ctx.services.on_shutdown);
    return Json{{"shutting_down", true}};
  });
}

void register_config_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method("config.get", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    if (!ctx.services.config) return Error{ErrorCode::kUnavailable, "configuration is not available"};
    return ctx.services.config->get();
  });
  ex.register_method("config.set", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto values = r.object("values");
    if (auto s = r.finish(); !s) return s.error();
    if (!ctx.services.config) return Error{ErrorCode::kUnavailable, "configuration is not available"};
    auto saved = ctx.services.config->set(*values);
    if (!saved) return saved.error();
    // Settings the running engine can take at once are applied now; the rest at the next start.
    if (values->contains("group")) ctx.adopt_group_config((*saved)["group"]);
    const Json& e = (*saved)["engine"];
    if (values->contains("engine")) {
      const auto mode = sync::latency_mode_from_string(e["latency_mode"].get<std::string>());
      std::optional<Duration> custom;
      if (e.contains("latency_ms") && e["latency_ms"].is_number())
        custom = from_ms(e["latency_ms"].get<double>());
      if (mode) (void)ctx.engine.set_latency_mode(*mode, custom);
      if (auto q = dsp::resampler_quality_from_string(e["resampler_quality"].get<std::string>())) {
        ctx.engine.set_resampler_quality(*q);
      }
    }
    return saved;
  });
}

void register_source_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method("source.list", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    Json kinds = Json::array();
    if (ctx.services.sources) {
      for (const auto& k : ctx.services.sources->kinds())
        kinds.push_back({{"kind", k.name}, {"description", k.description}});
    }
    const auto st = ctx.engine.status();
    return Json{{"kinds", kinds}, {"current", st.source_name}, {"active", st.source_active}};
  });

  ex.register_method("source.select", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto kind = r.string("kind", 32);
    const auto params = r.object("params", false);
    if (auto s = r.finish(); !s) return s.error();
    if (!ctx.services.sources) return Error{ErrorCode::kUnavailable, "no sources available"};
    bool known = false;
    for (const auto& k : ctx.services.sources->kinds()) known = known || k.name == *kind;
    if (!known) return Error{ErrorCode::kNotFound, "unknown source kind"};
    auto src = ctx.services.sources->create(*kind, params.value_or(Json::object()));
    if (!src) return src.error();
    const std::string name = (*src)->info().name;
    ctx.engine.set_source(std::move(src).value());
    ctx.broadcast(make_event("source_changed", Json{{"source", name}}));
    return Json{{"source", name}};
  });
}

void register_telemetry_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method("telemetry.subscribe", [&ctx](const Json& p, const CallContext& c) -> Result<Json> {
    ParamReader r(p);
    const auto rate = r.number("rate_hz", 0.1, kMaxTelemetryHz);
    if (auto s = r.finish(); !s) return s.error();
    if (auto s = ctx.telemetry->subscribe(c.client, *rate, ctx.clock.now()); !s) return s.error();
    return Json{{"rate_hz", *rate}};
  });
  ex.register_method("telemetry.unsubscribe", [&ctx](const Json& p, const CallContext& c) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    ctx.telemetry->unsubscribe(c.client);
    return Json::object();
  });
}

// Runs on the control thread after a calibration job: successful measurements become the acoustic estimate
// and the stored value; failed ones change nothing.
void apply_calibration(ServerContext& ctx, const Json& report) {
  for (const auto& d : report.value("devices", Json::array())) {
    if (!d.value("ok", false)) continue;
    const DeviceId id{d["id"].get<std::string>()};
    // The engine's latency during the run was base + trim; the measurement replaces the base.
    const Duration base = from_ms(d["measured_ms"].get<double>()) - ctx.offsets.trim(id);
    const Duration stddev = from_ms(d.value("spread_ms", 0.0) / 2.0);
    if (base < Duration{0} || base > sync::kMaxDownstreamLatency) continue;
    ctx.estimator.set(id, sync::LatencySource::kAcoustic, base, stddev);
    if (ctx.services.latencies) ctx.services.latencies->record(id, base, stddev, "acoustic");
    (void)ctx.adopt_estimate(id);
  }
  ctx.broadcast(make_event("calibration_applied", Json{{"ok", report.value("ok", false)}}));
}

JobId submit_calibration(ServerContext& ctx, std::vector<DeviceId> ids) {
  auto* cal = ctx.services.calibration;
  auto* c = &ctx;
  return ctx.jobs->submit("calibration", [cal, ids = std::move(ids), c](JobContext& job) -> Result<Json> {
    auto report = cal->calibrate(job, ids);
    // Results are applied on the control thread, never from the job.
    if (report) c->executor->post([c, r = *report] { apply_calibration(*c, r); });
    return report;
  });
}

void register_calibration_commands(CommandExecutor& ex, ServerContext& ctx) {
  auto job_json = [](JobId id) { return Json{{"job", id}}; };

  ex.register_method("calibration.start",
                     [&ctx, job_json](const Json& p, const CallContext&) -> Result<Json> {
                       ParamReader r(p);
                       const auto devices = r.array("devices", 32, false);
                       if (auto s = r.finish(); !s) return s.error();
                       std::vector<DeviceId> ids;
                       for (const auto& d : devices.value_or(Json::array())) {
                         if (!d.is_string() || d.get_ref<const std::string&>().empty() ||
                             d.get_ref<const std::string&>().size() > 128) {
                           return Error{ErrorCode::kInvalidArgument, "devices must be device ids"};
                         }
                         ids.emplace_back(d.get<std::string>());
                       }
                       if (!ctx.services.calibration)
                         return Error{ErrorCode::kUnavailable, "calibration is not available"};
                       return job_json(submit_calibration(ctx, std::move(ids)));
                     });

  ex.register_method(
      "calibration.verify", [&ctx, job_json](const Json& p, const CallContext&) -> Result<Json> {
        ParamReader r(p);
        const auto id = read_device_id(r);
        if (auto s = r.finish(); !s) return s.error();
        if (!ctx.services.calibration) return Error{ErrorCode::kUnavailable, "calibration is not available"};
        auto* cal = ctx.services.calibration;
        return job_json(
            ctx.jobs->submit("verify", [cal, dev = *id](JobContext& job) { return cal->verify(job, dev); }));
      });

  ex.register_method("calibration.report", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    if (auto s = r.finish(); !s) return s.error();
    if (!ctx.services.calibration) return Error{ErrorCode::kUnavailable, "calibration is not available"};
    return ctx.services.calibration->last_report();
  });

  auto cancel = [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto job = r.integer("job", 1, std::numeric_limits<std::int64_t>::max());
    if (auto s = r.finish(); !s) return s.error();
    if (auto s = ctx.jobs->cancel(static_cast<JobId>(*job)); !s) return s.error();
    return Json{{"cancelled", *job}};
  };
  ex.register_method("calibration.cancel", cancel);
  ex.register_method("job.cancel", cancel);

  ex.register_method("job.status", [&ctx](const Json& p, const CallContext&) -> Result<Json> {
    ParamReader r(p);
    const auto job = r.integer("job", 1, std::numeric_limits<std::int64_t>::max());
    if (auto s = r.finish(); !s) return s.error();
    const auto ev = ctx.jobs->last_event(static_cast<JobId>(*job));
    if (!ev) return Error{ErrorCode::kNotFound, "no such job"};
    return Json{{"job", ev->id},
                {"kind", ev->kind},
                {"state", std::string(to_string(ev->state))},
                {"progress", ev->progress},
                {"message", ev->message},
                {"result", ev->result}};
  });
}

}  // namespace huysync::api::detail
