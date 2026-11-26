#include "zone.hpp"

#include <algorithm>

namespace huysync::api::detail {

Zone::Zone(std::string name, engine::Engine& engine, std::shared_ptr<engine::Engine> owned,
           util::Clock& clock, Services services, const ApiServerConfig& config, Broadcast broadcast,
           Send send, HeldElsewhere held, const ExtraCommands& extra)
    : name_(std::move(name)),
      owned_(std::move(owned)),
      ctx_(engine, clock, std::move(services), config.default_unknown_latency),
      executor_(clock, config.threaded),
      jobs_(
          [this](const JobEvent& ev) {
            ctx_.broadcast(make_event("job", Json{{"job", ev.id},
                                                  {"kind", ev.kind},
                                                  {"state", std::string(to_string(ev.state))},
                                                  {"progress", ev.progress},
                                                  {"message", ev.message},
                                                  {"result", ev.result}}));
          },
          config.threaded),
      opener_(clock, config.threaded),
      telemetry_([this](TimePoint now, bool spectrum) { return snapshot(now, spectrum); }),
      send_(std::move(send)) {
  ctx_.display_name = name_ == kMainZone ? "Main zone" : name_;
  ctx_.executor = &executor_;
  ctx_.jobs = &jobs_;
  ctx_.opener = &opener_;
  ctx_.telemetry = &telemetry_;
  ctx_.broadcast = std::move(broadcast);
  ctx_.held_elsewhere = std::move(held);
  if (ctx_.services.config) {
    const Json stored = ctx_.services.config->get();
    if (const auto g = stored.find("group"); g != stored.end()) ctx_.adopt_group_config(*g);
    if (const auto e = stored.find("engine"); e != stored.end() && e->is_object()) {
      if (const auto t = e->find("lipsync_trim_ms"); t != e->end() && t->is_number())
        ctx_.lipsync_trim = from_ms(t->get<double>());
    }
    if (const auto sc = stored.find("shortcuts"); sc != stored.end() && sc->is_object()) {
      std::map<std::string, std::string> flat;
      for (const auto& [k, v] : sc->items()) {
        if (v.is_string()) flat[k] = v.get<std::string>();
      }
      ctx_.shortcuts.from_flat(flat);
    }
    if (const auto nm = stored.find("names"); nm != stored.end() && nm->is_object()) {
      for (const auto& [id, given] : nm->items()) {
        if (given.is_string()) ctx_.names[id] = given.get<std::string>();
      }
    }
  }
  register_engine_commands(executor_, ctx_);
  register_source_commands(executor_, ctx_);
  register_config_commands(executor_, ctx_);
  register_device_commands(executor_, ctx_);
  register_group_commands(executor_, ctx_);
  register_output_commands(executor_, ctx_);
  register_frequency_commands(executor_, ctx_);
  register_calibration_commands(executor_, ctx_);
  register_telemetry_commands(executor_, ctx_);
  register_ownership_commands(executor_, ctx_);
  register_dynamics_commands(executor_, ctx_);
  register_hearing_commands(executor_, ctx_);
  register_shortcut_commands(executor_, ctx_);
  register_scene_commands(executor_, ctx_);
  register_room_commands(executor_, ctx_);
  register_lipsync_commands(executor_, ctx_);
  register_file_commands(executor_, ctx_);
  register_watch_commands(executor_, ctx_);
  if (extra) extra(executor_, *this);
  register_api_commands(executor_, ctx_);
  executor_.set_entitlements(ctx_.services.entitlements);
  // Known outputs that are here already join before the first client sees the state.
  ctx_.load_remembered();
  load_watch_delays(ctx_);
  load_scene_times(ctx_);
  join_all_known(ctx_);
  // The main zone starts playing what [group] start_source names (loopback by default: the desktop's
  // sound), when this daemon has that source; the other zones start silent.
  if (name_ == kMainZone && ctx_.start_source != "none" && ctx_.services.sources) {
    const auto kinds = ctx_.services.sources->kinds();
    if (std::any_of(kinds.begin(), kinds.end(),
                    [&](const SourceKind& k) { return k.name == ctx_.start_source; }))
      (void)select_source(ctx_, ctx_.start_source, Json::object());
  }
  for (auto* p : ctx_.services.providers) {
    subscriptions_.push_back(p->on_change([this](device::DeviceChange c, const device::DeviceInfo& info) {
      // Providers call from their own threads: the work is done on the executor's.
      executor_.post([this, c, info] { on_device_change(ctx_, c, info); });
    }));
  }
  // What exists before the first client connects is the starting point, not a change.
  ctx_.published_state = ctx_.build_state();
  executor_.set_after_work([this] {
    ctx_.remember_members();
    ctx_.publish_state();
  });
  executor_.set_tick(config.tick, [this](TimePoint now) { tick(now); });
  if (auto* desk = ctx_.services.desktop_volume) {
    desk->set(ctx_.engine.master_gain());
    // The desktop's volume keys: from the backend's thread, done on the executor's like any request.
    desk->on_change([this](double gain) {
      executor_.post([this, gain] {
        (void)ctx_.engine.set_master_gain(std::clamp(static_cast<float>(gain), 0.0F, Gain::kMaxLinear));
      });
    });
  }
}

Zone::~Zone() { stop(); }

void Zone::start() {
  stopped_ = false;
  executor_.start();
  opener_.start();
  jobs_.start();
}

void Zone::stop() {
  if (stopped_) return;
  stopped_ = true;
  if (auto* desk = ctx_.services.desktop_volume) desk->on_change({});
  subscriptions_.clear();
  jobs_.stop();
  // Work still with the opener is dropped: an output half-way in is closed, its client told "cancelled".
  opener_.stop();
  executor_.stop();
  ctx_.remember_members(true);
}

std::size_t Zone::run_pending() {
  // An output joining goes control thread -> opener -> control thread -> opener -> control thread: run the
  // two in turn until both are idle, so a request is answered within one run_pending, as before.
  const auto settle = [this] {
    std::size_t n = 0;
    for (;;) {
      const std::size_t step = executor_.run_pending() + opener_.run_pending();
      if (step == 0) return n;
      n += step;
    }
  };
  std::size_t n = settle();
  n += jobs_.run_pending();
  n += settle();  // results jobs posted back
  return n;
}

void Zone::submit(ClientId c, std::string message, std::function<void(std::string)> reply) {
  executor_.submit(c, std::move(message), std::move(reply));
}

void Zone::forget_client(ClientId c) {
  executor_.post([this, c] { telemetry_.unsubscribe(c); });
}

Json Zone::snapshot(TimePoint now, bool spectrum) {
  auto& e = ctx_.engine;
  Json devices = Json::array();
  for (const auto& o : e.outputs()) {
    Json d = ctx_.describe(o);
    if (spectrum) {
      if (const auto block = e.scope(o.id)) d["spectrum_db"] = spectrum_.analyze(*block);
    }
    devices.push_back(std::move(d));
  }
  Json j{{"t_ms", to_ms(now.time_since_epoch())},
         {"zone", name_},
         {"engine", to_json(e.status())},
         {"group", ctx_.group_summary()},
         {"devices", devices}};
  j["engine"]["volume"] = e.master_gain();
  j["engine"]["lipsync_ms"] =
      to_ms(std::max(Duration{0}, lipsync_latency(e.status(), e.config()) + ctx_.lipsync_trim));
  j["group"]["eq"] = group_eq_to_json(e.group_eq());
  const auto compressor = e.compressor();
  j["group"]["night"] = compressor == dsp::night_mode();
  j["group"]["compressor"] = compressor_to_json(compressor);
  j["group"]["scene"] = Json{{"current", ctx_.scene}, {"crossfading", ctx_.transition.has_value()}};
  if (spectrum) j["spectrum_hz"] = spectrum_.centres();
  if (ctx_.watch.open) j["watch"] = watch_telemetry_json(ctx_, now);
  return j;
}

void Zone::tick(TimePoint now) {
  tick_scenes(ctx_, now);
  tick_sleep(ctx_, now);
  tick_lipsync(ctx_);
  tick_codecs(ctx_, now);
  tick_battery(ctx_, now);
  tick_self_heal(ctx_, now);
  tick_watch(ctx_, now);
  // Device state changes become events.
  for (const auto& o : ctx_.engine.outputs()) {
    auto& last = last_state_[o.id];
    if (last != o.state) {
      last = o.state;
      ctx_.broadcast(make_event(
          "device_state", Json{{"id", o.id.str()}, {"state", std::string(engine::to_string(o.state))}}));
    }
    ctx_.health.update(o.id, now, o.xruns, o.resyncs, o.reconnects, o.state == engine::OutputState::kLost);
  }
  telemetry_.tick(now, [this](ClientId c, const Json& j) { send_(c, dump(j)); });
}

}  // namespace huysync::api::detail
