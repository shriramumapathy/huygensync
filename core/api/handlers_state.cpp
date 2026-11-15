// Command groups: api (the schema) and state (the whole controllable state and its change events).
#include <algorithm>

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
       "A device appeared, went away or changed: {change, id, name, kind, known, in_group}. Known devices "
       "were in the group before and join again by themselves; unknown ones are only announced."},
      {"job", "A job was queued, made progress, or ended; its result is in the last one."},
      {"calibration_applied", "The results of a calibration were taken over as the outputs' delays."},
      {"ownership_changed", "The outputs were taken from the desktop or given back."},
      {"scene",
       "A scene began to crossfade ({name, crossfade_ms}) or reached its stored state ({name, done})."},
      {"room",
       "A room measurement finished ({measured}), or its proposal was applied ({applied: [ids]}) or undone "
       "({undone: [ids]})."},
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
    Json out{{"name", o.name},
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
  return Json{{"engine",
               {{"latency_mode", std::string(sync::to_string(st.latency_mode))},
                {"group_latency_ms", to_ms(st.group_latency)},
                {"resampler_quality", std::string(dsp::to_string(engine.config().quality))},
                {"volume", engine.master_gain()}}},
              {"group",
               {{"kind", std::string(to_string(group_kind))},
                {"auto_calibrate", auto_calibrate},
                {"auto_join", auto_join},
                {"compressor", compressor_to_json(engine.compressor())},
                {"night", engine.compressor() == dsp::night_mode()},
                {"scene", {{"current", scene}, {"crossfading", transition.has_value()}}},
                {"sleep_minutes", sleep ? sleep->minutes : 0.0},
                {"room", {{"measured", room_proposal.has_value()}, {"applied", !room_undo.empty()}}},
                {"eq", group_eq_to_json(engine.group_eq())},
                {"layout", layout_name(all)},
                {"members", std::move(members)},
                {"waiting", std::move(waiting)}}},
              {"outputs", std::move(outputs)},
              {"source",
               {{"kind", source_kind},
                {"name", st.source_name},
                {"active", st.source_active},
                {"loudness", loudness_to_json(st.loudness)}}},
              {"ownership", ownership_json(*this)}};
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
