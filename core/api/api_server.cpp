#include "huysync/api/api_server.hpp"

#include <map>
#include <mutex>

#include "huysync/api/spectrum.hpp"
#include "huysync/api/telemetry_hub.hpp"

#include "server_context.hpp"

namespace huysync::api {

using detail::join_all_known;

class ApiServer::Impl {
 public:
  Impl(engine::Engine& engine, util::Clock& clock, Services services, ApiServerConfig config)
      : config_(config),
        ctx_(engine, clock, std::move(services), config.default_unknown_latency),
        executor_(clock, config.threaded),
        jobs_([this](const JobEvent& ev) { on_job_event(ev); }, config.threaded),
        telemetry_([this](TimePoint now, bool spectrum) { return snapshot(now, spectrum); }) {
    ctx_.executor = &executor_;
    ctx_.jobs = &jobs_;
    ctx_.telemetry = &telemetry_;
    ctx_.broadcast = [this](const Json& j) { broadcast(j); };
    if (ctx_.services.config) {
      const Json stored = ctx_.services.config->get();
      if (const auto g = stored.find("group"); g != stored.end()) ctx_.adopt_group_config(*g);
    }
    detail::register_engine_commands(executor_, ctx_);
    detail::register_source_commands(executor_, ctx_);
    detail::register_config_commands(executor_, ctx_);
    detail::register_device_commands(executor_, ctx_);
    detail::register_group_commands(executor_, ctx_);
    detail::register_output_commands(executor_, ctx_);
    detail::register_frequency_commands(executor_, ctx_);
    detail::register_calibration_commands(executor_, ctx_);
    detail::register_telemetry_commands(executor_, ctx_);
    detail::register_ownership_commands(executor_, ctx_);
    detail::register_dynamics_commands(executor_, ctx_);
    detail::register_scene_commands(executor_, ctx_);
    detail::register_room_commands(executor_, ctx_);
    detail::register_api_commands(executor_, ctx_);
    executor_.set_entitlements(ctx_.services.entitlements);
    // Known outputs that are here already join before the first client sees the state.
    ctx_.load_remembered();
    detail::load_scene_times(ctx_);
    join_all_known(ctx_);
    for (auto* p : ctx_.services.providers) {
      subscriptions_.push_back(p->on_change([this](device::DeviceChange c, const device::DeviceInfo& info) {
        // Providers call from their own threads: the work is done on the executor's.
        executor_.post([this, c, info] { detail::on_device_change(ctx_, c, info); });
      }));
    }
    // What exists before the first client connects is the starting point, not a change.
    ctx_.published_state = ctx_.build_state();
    executor_.set_after_work([this] {
      ctx_.remember_members();
      ctx_.publish_state();
    });
    executor_.set_tick(config.tick, [this](TimePoint now) { tick(now); });
  }

  ~Impl() { stop(); }

  // Each transport gets an adapter so client ids are unique across transports.
  class Adapter final : public TransportSink {
   public:
    Adapter(Impl& impl, Transport& t, ClientId base) : impl_(impl), transport_(t), base_(base) {}
    void on_open(ClientId c) override { impl_.opened(base_ + c, this); }
    void on_message(ClientId c, std::string m) override { impl_.message(base_ + c, std::move(m)); }
    void on_close(ClientId c) override { impl_.closed(base_ + c); }
    bool send(ClientId global, std::string m) { return transport_.send(global - base_, std::move(m)); }
    Transport& transport() { return transport_; }

   private:
    Impl& impl_;
    Transport& transport_;
    ClientId base_;
  };

  void add_transport(Transport& t) {
    const ClientId base = static_cast<ClientId>(adapters_.size() + 1) << 40;
    adapters_.push_back(std::make_unique<Adapter>(*this, t, base));
  }

  Status start() {
    stopped_ = false;
    executor_.start();
    jobs_.start();
    for (auto& a : adapters_) {
      if (auto s = a->transport().start(*a); !s) return s;
    }
    return ok_status();
  }

  // Idempotent: a stopped server never touches its transports again (they may already be gone).
  void stop() {
    if (stopped_) return;
    stopped_ = true;
    for (auto& a : adapters_) a->transport().stop();
    subscriptions_.clear();
    jobs_.stop();
    executor_.stop();
    ctx_.remember_members(true);
  }

  std::size_t run_pending() {
    std::size_t n = executor_.run_pending();
    n += jobs_.run_pending();
    n += executor_.run_pending();  // results jobs posted back
    return n;
  }

  CommandExecutor& executor() { return executor_; }
  JobManager& jobs() { return jobs_; }
  std::size_t clients() const {
    const std::lock_guard lock(mutex_);
    return clients_.size();
  }

 private:
  void opened(ClientId c, Adapter* a) {
    const std::lock_guard lock(mutex_);
    clients_[c] = a;
  }
  void closed(ClientId c) {
    {
      const std::lock_guard lock(mutex_);
      clients_.erase(c);
    }
    executor_.post([this, c] { telemetry_.unsubscribe(c); });
  }
  void message(ClientId c, std::string m) {
    executor_.submit(c, std::move(m), [this, c](std::string reply) { send(c, std::move(reply)); });
  }
  void send(ClientId c, std::string m) {
    Adapter* a = nullptr;
    {
      const std::lock_guard lock(mutex_);
      const auto it = clients_.find(c);
      if (it == clients_.end()) return;  // the client went away mid-request: drop the reply
      a = it->second;
    }
    a->send(c, std::move(m));
  }
  void broadcast(const Json& j) {
    const std::string text = dump(j);
    std::vector<std::pair<ClientId, Adapter*>> targets;
    {
      const std::lock_guard lock(mutex_);
      targets.assign(clients_.begin(), clients_.end());
    }
    for (auto& [c, a] : targets) a->send(c, text);
  }

  void on_job_event(const JobEvent& ev) {
    broadcast(make_event("job", Json{{"job", ev.id},
                                     {"kind", ev.kind},
                                     {"state", std::string(to_string(ev.state))},
                                     {"progress", ev.progress},
                                     {"message", ev.message},
                                     {"result", ev.result}}));
  }

  Json snapshot(TimePoint now, bool spectrum) {
    Json devices = Json::array();
    for (const auto& o : ctx_.engine.outputs()) {
      Json d = ctx_.describe(o);
      if (spectrum) {
        if (const auto block = ctx_.engine.scope(o.id)) d["spectrum_db"] = spectrum_.analyze(*block);
      }
      devices.push_back(std::move(d));
    }
    Json j{{"t_ms", to_ms(now.time_since_epoch())},
           {"engine", detail::to_json(ctx_.engine.status())},
           {"group", ctx_.group_summary()},
           {"devices", devices}};
    j["engine"]["volume"] = ctx_.engine.master_gain();
    j["engine"]["lipsync_ms"] = to_ms(detail::lipsync_latency(ctx_.engine.status(), ctx_.engine.config()));
    j["group"]["eq"] = detail::group_eq_to_json(ctx_.engine.group_eq());
    const auto compressor = ctx_.engine.compressor();
    j["group"]["night"] = compressor == dsp::night_mode();
    j["group"]["compressor"] = detail::compressor_to_json(compressor);
    j["group"]["scene"] = Json{{"current", ctx_.scene}, {"crossfading", ctx_.transition.has_value()}};
    if (spectrum) j["spectrum_hz"] = spectrum_.centres();
    return j;
  }

  void tick(TimePoint now) {
    detail::tick_scenes(ctx_, now);
    detail::tick_sleep(ctx_, now);
    detail::tick_lipsync(ctx_);
    // Device state changes become events.
    for (const auto& o : ctx_.engine.outputs()) {
      auto& last = last_state_[o.id];
      if (last != o.state) {
        last = o.state;
        broadcast(make_event("device_state",
                             Json{{"id", o.id.str()}, {"state", std::string(engine::to_string(o.state))}}));
      }
      ctx_.health.update(o.id, now, o.xruns, o.resyncs, o.reconnects, o.state == engine::OutputState::kLost);
    }
    telemetry_.tick(now, [this](ClientId c, const Json& j) { send(c, dump(j)); });
  }

  ApiServerConfig config_;
  detail::ServerContext ctx_;
  CommandExecutor executor_;
  JobManager jobs_;
  TelemetryHub telemetry_;
  SpectrumAnalyzer spectrum_;
  std::vector<std::unique_ptr<Adapter>> adapters_;
  mutable std::mutex mutex_;
  std::map<ClientId, Adapter*> clients_;
  std::map<DeviceId, engine::OutputState> last_state_;
  std::vector<device::Subscription> subscriptions_;
  bool stopped_ = true;
};

ApiServer::ApiServer(engine::Engine& engine, util::Clock& clock, Services services, ApiServerConfig config)
    : impl_(std::make_unique<Impl>(engine, clock, std::move(services), config)) {}
ApiServer::~ApiServer() = default;
void ApiServer::add_transport(Transport& t) { impl_->add_transport(t); }
Status ApiServer::start() { return impl_->start(); }
void ApiServer::stop() { impl_->stop(); }
std::size_t ApiServer::run_pending() { return impl_->run_pending(); }
CommandExecutor& ApiServer::executor() { return impl_->executor(); }
JobManager& ApiServer::jobs() { return impl_->jobs(); }
std::size_t ApiServer::clients() const { return impl_->clients(); }

}  // namespace huysync::api
