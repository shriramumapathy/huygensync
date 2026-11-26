// Command groups: api (the schema) and state (the whole controllable state and its change events).
#include <algorithm>

#include "huysync/api/doctor.hpp"
#include "huysync/api/state.hpp"

#include "server_context.hpp"

namespace huysync::api {

const std::vector<EventSpec>& event_catalogue() {
  static const std::vector<EventSpec> events{
      {"state",
       "The controllable state changed: {revision, patch}, a merge patch on what state.get returns."},
      {"group_changed",
       "An output was added (auto: true when a known output joined by itself) or removed, the group was "
       "configured, or a profile was loaded."},
      {"source_changed", "Another source was selected."},
      {"device_state", "One output changed state (starting, locked, degraded, ...)."},
      {"device_changed",
       "A device appeared, went away, changed or was renamed: {change, id, name, kind, known, in_group}. "
       "Known devices "
       "were in the group before and join again by themselves; unknown ones are only announced."},
      {"job", "A job was queued, made progress, or ended; its result is in the last one."},
      {"codec_changed",
       "A Bluetooth speaker now plays another codec ({id, codec}). In the group, it takes the delay measured "
       "before with that codec ({latency_ms}), or is measured again ({job}), or, when the group does not "
       "measure by itself, the event says it should be ({measure})."},
      {"battery",
       "A speaker's battery crossed a threshold ({id, percent, change: warn | low | leave | charged, level, "
       "minutes_left, text}). At leave it fades out of the group when another output keeps playing; at "
       "charged it joins again."},
      {"shortcuts_changed", "The keyboard shortcuts changed: the whole table, as shortcuts.get returns it."},
      {"self_heal",
       "A quiet check of one output's timing began ({id, listening: true, why}: the microphone is on) or "
       "ended ({id, listening: false, reason, error_ms, corrected_ms when its delay was moved})."},
      {"calibration_applied", "The results of a calibration were taken over as the outputs' delays."},
      {"ownership_changed", "The outputs were taken from the desktop or given back."},
      {"scene",
       "A scene began to crossfade ({name, crossfade_ms}) or reached its stored state ({name, done})."},
      {"room",
       "A room measurement finished ({measured}), or its proposal was applied ({applied: [ids]}) or undone "
       "({undone: [ids]})."},
      {"zone_changed", "A zone was created ({created: name}) or removed ({removed: name})."},
      {"remote_changed", "A paired device was revoked ({revoked: id}) or a guest invited ({invited: id})."},
      {"sleep", "The sleep timer ran out: the volume faded and the source stopped ({ended: true})."},
  };
  return events;
}

}  // namespace huysync::api

namespace huysync::api::detail {

Json ServerContext::build_state() const {
  const auto st = engine.status();
  Json members = Json::array();
  Json outputs = Json::object();
  const auto all = engine.outputs();
  for (const auto& o : all) {
    members.push_back(o.id.str());
    const auto e = estimator.estimate(o.id);
    Json out{{"name", name_of(o.id, o.name)},
             {"state", std::string(engine::to_string(o.state))},
             {"gain", o.params.gain},
             {"muted", o.params.muted},
             {"solo", o.params.solo},
             {"eq", eq_to_json(o.params.eq)},
             {"trim_ms", to_ms(offsets.trim(o.id))},
             {"latency_ms", to_ms(o.downstream_latency)},
             {"latency_source", e ? std::string(sync::to_string(e->source)) : "default"}};
    add_mix(out, o.params.mix);
    add_frequency(out, o.params);
    outputs[o.id.str()] = std::move(out);
  }
  // Outputs the group had that are not here now: they join by themselves when they appear.
  Json waiting = Json::array();
  for (const auto& [id, m] : remembered) {
    if (std::none_of(all.begin(), all.end(), [&](const auto& o) { return o.id.str() == id; }))
      waiting.push_back(id);
  }
  return Json{
      {"engine",
       {{"latency_mode", std::string(sync::to_string(st.latency_mode))},
        {"group_latency_ms", to_ms(st.group_latency)},
        {"resampler_quality", std::string(dsp::to_string(engine.config().quality))},
        {"volume", engine.master_gain()},
        {"lipsync_ms", to_ms(std::max(Duration{0}, lipsync_latency(st, engine.config()) + lipsync_trim))},
        {"lipsync_trim_ms", to_ms(lipsync_trim)}}},
      {"group",
       {{"kind", std::string(to_string(group_kind))},
        {"auto_calibrate", auto_calibrate},
        {"auto_join", auto_join},
        {"codec_policy", codec_auto ? "auto" : "fixed"},
        {"start_source", start_source},
        {"self_heal", heal_json()},
        {"voice",
         {{"dialogue", engine.voice().dialogue},
          {"amount", engine.voice().amount},
          {"mono", engine.voice().mono}}},
        {"compressor", compressor_to_json(engine.compressor())},
        {"night", engine.compressor() == dsp::night_mode()},
        {"scene", {{"current", scene}, {"crossfading", transition.has_value()}}},
        {"sleep_minutes", sleep ? sleep->minutes : 0.0},
        {"room", {{"measured", room_proposal.has_value()}, {"applied", !room_undo.empty()}}},
        {"eq", group_eq_to_json(engine.group_eq())},
        {"layout", layout_name(all)},
        {"members", std::move(members)},
        {"joining", joining_json()},
        {"waiting", std::move(waiting)}}},
      {"outputs", std::move(outputs)},
      {"source",
       {{"kind", source_kind},
        {"name", st.source_name},
        {"active", st.source_active},
        {"loudness", loudness_to_json(st.loudness)},
        {"mix", source_kind == "mix" && services.sources ? services.sources->mix_state() : Json::array()}}},
      {"ownership", ownership_json(*this)},
      {"watch", watch_state_json(*this)}};
}

// The outputs on their way into the group (found and opened off the control thread), by name.
Json ServerContext::joining_json() const {
  Json out = Json::array();
  for (const auto& [id, j] : joining) {
    if (!j.cancelled && j.epoch == group_epoch) out.push_back(Json{{"id", id.str()}, {"name", j.name}});
  }
  return out;
}

void ServerContext::publish_state() {
  Json now = build_state();
  if (now == published_state) return;
  Json patch = state_diff(published_state, now);
  published_state = std::move(now);
  ++revision;
  if (broadcast) broadcast(make_event("state", Json{{"revision", revision}, {"patch", std::move(patch)}}));
}

void register_api_commands(CommandExecutor& ex, ServerContext& ctx) {
  ex.register_method(
      {"state.get",
       "Everything a frontend can change, with a revision; later changes arrive as 'state' events.",
       {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
        // Anything not yet announced goes out first, so the reply and the events never disagree.
        ctx.publish_state();
        Json j = ctx.published_state;
        j["revision"] = ctx.revision;
        return j;
      });

  ex.register_method({"system.web_url",
                      "The web UI's address on this computer, ready to open (it carries the session token).",
                      {}},
                     [&ctx](const Args&, const CallContext&) -> Result<Json> {
                       const std::string url = ctx.services.web_url ? ctx.services.web_url() : std::string();
                       if (url.empty())
                         return Error{ErrorCode::kUnavailable, "the web UI is off (huysyncd --http)"};
                       return Json{{"url", url}};
                     });
  ex.register_method(
      {"mqtt.status",
       "Home Assistant through an MQTT broker: whether it is on ([mqtt] in the configuration), connected, "
       "to which broker, and what went wrong.",
       {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
        if (!ctx.services.mqtt_status) return Json{{"enabled", false}, {"connected", false}};
        return ctx.services.mqtt_status();
      });
  ex.register_method(
      {"receivers.list",
       "AirPlay and Spotify Connect receivers that play into HuygenSync: whether each is installed, set up "
       "to play into the HuygenSync sink, running, and what it plays. HuygenSync never starts them.",
       {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
        Json list = Json::array();
        if (ctx.services.receivers) {
          for (const auto& r : ctx.services.receivers->receivers()) list.push_back(to_json(r));
        }
        return Json{{"receivers", list},
                    {"looked", ctx.services.receivers != nullptr},
                    {"note",
                     "Chromecast cannot be offered: only devices Google certifies may receive a cast. "
                     "Snapcast or a DLNA renderer playing into the HuygenSync sink work like these."}};
      });
  ex.register_method(
      {"system.doctor", "What is wrong, if anything, and what to do about it.", {}},
      [&ctx](const Args&, const CallContext&) -> Result<Json> {
        DoctorFacts f;
        if (ctx.services.ownership) {
          const auto own = ctx.services.ownership->status();
          f.ownership_available = true;
          f.owned = own.state == device::OwnershipState::kOwned;
          f.ownership_problems = own.problems;
          for (const auto& h : own.headphones)
            if (h.split == "needs_setup") f.headphones_need_setup.push_back(h.card);
        }
        f.bluetooth = ctx.services.bluetooth != nullptr;
        f.microphone = ctx.services.calibration != nullptr;
        f.group_kind = std::string(to_string(ctx.group_kind));
        f.auto_calibrate = ctx.auto_calibrate;
        for (const auto& o : ctx.engine.outputs()) {
          const auto e = ctx.estimator.estimate(o.id);
          f.outputs.push_back({o.id.str(), o.name, std::string(engine::to_string(o.state)),
                               std::string(to_string(rate_health(ctx.health.window(o.id)))),
                               e ? std::string(sync::to_string(e->source)) : "default", o.params.muted});
        }
        const Json state = ctx.build_state();  // held: a range-for over part of a temporary would dangle
        for (const auto& w : state["group"]["waiting"]) f.waiting.push_back(w.get<std::string>());
        const auto st = ctx.engine.status();
        f.source = st.source_name;
        f.source_active = st.source_active;
        const Json sync = ctx.group_summary()["sync"];
        f.sync_verdict = sync.value("verdict", std::string("idle"));
        f.skew_ms = sync.value("skew_ms", 0.0);
        f.volume = ctx.engine.master_gain();
        if (ctx.services.receivers) f.receivers = ctx.services.receivers->receivers();
        Json findings = Json::array();
        bool error = false;
        for (const auto& x : diagnose(f)) {
          error = error || x.severity == Severity::kError;
          findings.push_back(Json{{"code", x.code},
                                  {"severity", std::string(to_string(x.severity))},
                                  {"title", x.title},
                                  {"fix", x.fix}});
        }
        return Json{{"ok", !error}, {"findings", findings}};
      });

  ex.register_method({"api.schema",
                      "Every method with its parameters and their limits, and every event type.",
                      {param::choice("format", {"json", "markdown"}).optional().note("absent: json")}},
                     [&ex](const Args& a, const CallContext&) -> Result<Json> {
                       const auto methods = ex.methods();
                       if (a.opt_str("format").value_or("json") == "markdown") {
                         return Json{{"markdown", schema_markdown(methods, event_catalogue())}};
                       }
                       return schema_json(methods, event_catalogue());
                     });
}

}  // namespace huysync::api::detail
