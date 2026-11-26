// Command groups: engine, source, telemetry.
#include "huysync/api/params.hpp"
#include "huysync/api/seat_anchor.hpp"

#include "server_context.hpp"

namespace huysync::api::detail {

void register_engine_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"engine.status", "What the engine is doing now, and the group's sync level.", {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
        const auto st = ctx.engine.status();
        Json j = to_json(st);
        j["protocol"] = kProtocolVersion;
        j["lipsync_ms"] =
            to_ms(std::max(Duration{0}, lipsync_latency(st, ctx.engine.config()) + ctx.lipsync_trim));
        j["group"] = ctx.group_summary();
        // Handlers that held up the control thread (every other request waits behind them).
        if (ctx.executor != nullptr) {
          Json slow = Json::array();
          for (const auto& [name, t] : ctx.executor->slow_methods(std::chrono::milliseconds(5))) {
            slow.push_back({{"method", name},
                            {"calls", t.calls},
                            {"slowest_ms", to_ms(t.slowest)},
                            {"mean_ms", to_ms(t.total) / static_cast<double>(t.calls)}});
          }
          j["slow_api"] = std::move(slow);
          // Requests answered later (group.add: the device opens off the control thread): how long the
          // caller waited, which held up no one else.
          Json later = Json::array();
          for (const auto& [name, t] : ctx.executor->timings()) {
            if (t.deferred > 0) {
              later.push_back(
                  {{"method", name}, {"calls", t.deferred}, {"slowest_reply_ms", to_ms(t.slowest_reply)}});
            }
          }
          j["answered_later"] = std::move(later);
        }
        return j;
      });

  ex.register_method(
      {"engine.set_latency_mode",
       "How far ahead of the speakers the group plays: a named mode, or 'custom' with a value.",
       {param::choice("mode", {"low", "balanced", "safe", "custom"}),
        param::number("ms", 0.0, to_ms(sync::kMaxGroupLatency)).optional().note("only with mode 'custom'")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const auto ms = a.opt_num("ms");
        const auto m = *sync::latency_mode_from_string(a.str("mode"));
        if (m == sync::LatencyMode::kCustom && !ms)
          return Error{ErrorCode::kInvalidArgument, "custom mode needs 'ms'"};
        if (m != sync::LatencyMode::kCustom && ms)
          return Error{ErrorCode::kInvalidArgument, "'ms' is only for custom"};
        std::optional<Duration> custom;
        if (ms) custom = from_ms(*ms);
        if (auto s = ctx.engine.set_latency_mode(m, custom); !s) return s.error();
        return Json{{"group_latency_ms", to_ms(ctx.engine.status().group_latency)}};
      });

  ex.register_method({"engine.set_resampler_quality",
                      "The resampler used by outputs added from now on.",
                      {param::choice("quality", {"fast", "balanced", "best"})}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const std::string& q = a.str("quality");
                       ctx.engine.set_resampler_quality(*dsp::resampler_quality_from_string(q));
                       return Json{{"quality", q}, {"applies_to", "outputs added from now on"}};
                     });

  ex.register_method({"engine.shutdown", "Stops the daemon; the desktop gets its outputs back.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       if (!ctx.services.on_shutdown)
                         return Error{ErrorCode::kUnavailable, "shutdown is not available here"};
                       // Reply first; the owner stops the server after this command returns.
                       ctx.executor->post(ctx.services.on_shutdown);
                       return Json{{"shutting_down", true}};
                     });
}

void register_config_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method({"config.get", "The saved settings, in the configuration file's sections.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       if (!ctx.services.config)
                         return Error{ErrorCode::kUnavailable, "configuration is not available"};
                       return ctx.services.config->get();
                     });
  ex.register_method(
      {"config.set",
       "Merges settings into the saved configuration; what the running engine can take is applied at once.",
       {param::object("values").note("any subset of what config.get returns; checked by the configuration")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        const Json* values = &a.json("values");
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
  ex.register_method({"source.list", "The kinds of source that can be selected, and the current one.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       Json kinds = Json::array();
                       if (ctx.services.sources) {
                         for (const auto& k : ctx.services.sources->kinds())
                           kinds.push_back({{"kind", k.name}, {"description", k.description}});
                       }
                       const auto st = ctx.engine.status();
                       return Json{
                           {"kinds", kinds}, {"current", st.source_name}, {"active", st.source_active}};
                     });

  ex.register_method(
      {"source.select",
       "Replaces what the group plays.",
       {param::string("kind", 32).note("one of the kinds source.list returns"),
        param::object("params").optional().note("depends on the kind; checked by the source")}},
      [&ctx](const Args& a, const CallContext&) -> Result<Json> {
        return select_source(ctx, a.str("kind"), a.opt_json("params").value_or(Json::object()));
      });
}

Result<Json> select_source(ServerContext& ctx, const std::string& kind, const Json& params) {
  if (!ctx.services.sources) return Error{ErrorCode::kUnavailable, "no sources available"};
  bool known = false;
  for (const auto& k : ctx.services.sources->kinds()) known = known || k.name == kind;
  if (!known) return Error{ErrorCode::kNotFound, "unknown source kind"};
  // System audio comes in through an endpoint the desktop lists: it carries the zone's name.
  Json with = params;
  const auto label = [&ctx](Json& p) {
    if (p.is_object() && !p.contains("label")) p["label"] = ctx.display_name;
  };
  if (kind == "loopback") label(with);
  if (kind == "mix" && with.is_object() && with.contains("sources") && with["sources"].is_array()) {
    for (auto& item : with["sources"]) {
      if (!item.is_object() || item.value("kind", "") != "loopback") continue;
      if (!item.contains("params")) item["params"] = Json::object();
      label(item["params"]);
    }
  }
  auto src = ctx.services.sources->create(kind, with);
  if (!src) return src.error();
  const std::string name = (*src)->info().name;
  ctx.engine.set_source(std::move(src).value());
  ctx.source_kind = kind;
  ctx.broadcast(make_event("source_changed", Json{{"source", name}}));
  return Json{{"source", name}};
}

void register_file_commands(CommandExecutor& ex, ServerContext& ctx) {
  // The reply waits for the person: the dialog is open on the computer's screen until they choose or close
  // it, and every other request is answered meanwhile.
  ex.register_method(
      {"source.pick_file",
       "Opens the desktop's file chooser on this computer and answers with the file picked (cancelled if "
       "the dialog was closed). The computer only.",
       {param::choice("kind", {"audio", "video"}).optional().note("which files it offers; absent: audio")}},
      [&ctx](const Args& a, const CallContext& call) -> Result<Json> {
        if (!ctx.services.file_picker)
          return Error{ErrorCode::kUnavailable, "this computer has no file chooser HuygenSync can open"};
        auto respond = call.defer();
        auto* executor = ctx.executor;
        const bool video = a.opt_str("kind").value_or("audio") == "video";
        ctx.services.file_picker->pick(video ? "Choose a video to watch" : "Choose a file to play",
                                       video ? FilePicker::Kind::kVideo : FilePicker::Kind::kAudio,
                                       [executor, respond](Result<std::string> r) {
                                         executor->post([respond, r = std::move(r)]() mutable {
                                           if (!r) return respond(r.error());
                                           respond(Json{{"path", *r}});
                                         });
                                       });
        return Json::object();
      });
}

void register_telemetry_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method({"telemetry.subscribe",
                      "Starts (or changes the rate of) this client's telemetry notifications.",
                      {param::number("rate_hz", 0.1, kMaxTelemetryHz),
                       param::boolean("spectrum")
                           .optional()
                           .note("true: each output's spectrum is included; absent: false")}},
                     [&ctx](const Args& a, const CallContext& c) -> Result<Json> {
                       const double rate = a.num("rate_hz");
                       const bool spectrum = a.opt_flag("spectrum").value_or(false);
                       if (auto s = ctx.telemetry->subscribe(c.client, rate, ctx.clock.now(), spectrum); !s)
                         return s.error();
                       return Json{{"rate_hz", rate}, {"spectrum", spectrum}};
                     });
  ex.register_method({"telemetry.unsubscribe", "Stops this client's telemetry notifications.", {}},
                     [&ctx](const Args&, const CallContext& c) -> Result<Json> {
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
    if (ctx.services.latencies)
      ctx.services.latencies->record(id, codec_of(ctx, id), base, stddev, "acoustic");
    (void)ctx.adopt_estimate(id);
  }
  ctx.broadcast(make_event("calibration_applied", Json{{"ok", report.value("ok", false)}}));
}

// Which outputs' current latency is known rather than guessed, and how well: a measurement with this
// computer's microphone first, then a device's own delay report. Read on the control thread, for a job.
std::map<DeviceId, double> known_latencies(const ServerContext& ctx) {
  std::map<DeviceId, double> out;
  for (const auto& o : ctx.engine.outputs()) {
    const auto e = ctx.estimator.estimate(o.id);
    if (!e) continue;
    if (e->source == sync::LatencySource::kAcoustic) out[o.id] = 2.0 + e->confidence;
    if (e->source == sync::LatencySource::kDelayReport) out[o.id] = 1.0 + e->confidence;
  }
  return out;
}

JobId submit_calibration(ServerContext& ctx, std::vector<DeviceId> ids, std::string mic) {
  auto* cal = ctx.services.calibration;
  auto* c = &ctx;
  const JobId id = ctx.jobs->submit(
      "calibration",
      [cal, ids = std::move(ids), c, mic = std::move(mic),
       known = known_latencies(ctx)](JobContext& job) -> Result<Json> {
        auto report = cal->calibrate(job, ids, mic);
        if (report && mic == "phone") {
          report = anchor_seat(std::move(*report), [&known](const DeviceId& d) -> std::optional<double> {
            const auto it = known.find(d);
            return it == known.end() ? std::nullopt : std::optional(it->second);
          });
          cal->replace_last_report(*report);
        }
        // Results are applied on the control thread, never from the job.
        if (report) c->executor->post([c, r = *report] { apply_calibration(*c, r); });
        return report;
      });
  ctx.last_calibration = id;
  return id;
}

void register_calibration_commands(CommandExecutor& ex, ServerContext& ctx) {
  auto job_json = [](JobId id) { return Json{{"job", id}}; };

  ex.register_method(
      {"calibration.start",
       "Measures each output's delay with test sweeps and the microphone. Returns a job.",
       {param::array("devices", 32).optional().note("device ids; absent: the whole group"),
        param::choice("mic", {"computer", "phone"})
            .optional()
            .note("phone: the paired phone that is listening, at the seat")}},
      [&ctx, job_json](const Args& a, const CallContext&) -> Result<Json> {
        std::vector<DeviceId> ids;
        for (const auto& d : a.opt_json("devices").value_or(Json::array())) {
          if (!d.is_string() || d.get_ref<const std::string&>().empty() ||
              d.get_ref<const std::string&>().size() > 128) {
            return Error{ErrorCode::kInvalidArgument, "devices must be device ids"};
          }
          ids.emplace_back(d.get<std::string>());
        }
        if (!ctx.services.calibration) return Error{ErrorCode::kUnavailable, "calibration is not available"};
        const std::string mic = a.opt_str("mic").value_or("computer");
        return job_json(submit_calibration(ctx, std::move(ids), mic == "phone" ? "phone" : ""));
      });

  ex.register_method(
      {"calibration.verify",
       "Measures one output again without changing anything, to check a calibration. Returns a job.",
       {param::device_id()}},
      [&ctx, job_json](const Args& a, const CallContext&) -> Result<Json> {
        if (!ctx.services.calibration) return Error{ErrorCode::kUnavailable, "calibration is not available"};
        auto* cal = ctx.services.calibration;
        return job_json(ctx.jobs->submit(
            "verify", [cal, dev = a.id()](JobContext& job) { return cal->verify(job, dev); }));
      });

  ex.register_method({"calibration.report", "The result of the last calibration.", {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       if (!ctx.services.calibration)
                         return Error{ErrorCode::kUnavailable, "calibration is not available"};
                       return ctx.services.calibration->last_report();
                     });

  const auto job_param = [] { return param::integer("job", 1, std::numeric_limits<std::int64_t>::max()); };
  auto cancel = [&ctx](const Args& a, const CallContext&) -> Result<Json> {
    const std::int64_t job = a.integer("job");
    if (auto s = ctx.jobs->cancel(static_cast<JobId>(job)); !s) return s.error();
    return Json{{"cancelled", job}};
  };
  ex.register_method({"calibration.cancel", "Cancels a calibration job.", {job_param()}}, cancel);
  ex.register_method({"job.cancel", "Cancels a queued or running job.", {job_param()}}, cancel);

  ex.register_method({"job.status", "The last reported state of a job.", {job_param()}},
                     [&ctx](const Args& a, const CallContext&) -> Result<Json> {
                       const auto ev = ctx.jobs->last_event(static_cast<JobId>(a.integer("job")));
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
