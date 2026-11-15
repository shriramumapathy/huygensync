#include "huysync/engine/engine.hpp"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>
#include <thread>

#include "huysync/timeline/timeline_ring.hpp"

#include "ingest_worker.hpp"
#include "output_channel.hpp"
#include "output_worker.hpp"
#include "sync_worker.hpp"

namespace huysync::engine {

std::string_view to_string(OutputState s) noexcept {
  switch (s) {
    case OutputState::kDiscovered:
      return "discovered";
    case OutputState::kPaired:
      return "paired";
    case OutputState::kConnecting:
      return "connecting";
    case OutputState::kOpening:
      return "opening";
    case OutputState::kPriming:
      return "priming";
    case OutputState::kLocked:
      return "locked";
    case OutputState::kDegraded:
      return "degraded";
    case OutputState::kLost:
      return "lost";
  }
  return "unknown";
}

namespace {

using detail::OutputChannel;
using detail::OutputWorker;
using detail::ScheduleState;

// Every change of the schedule moves the whole group, and the group latency only has to cover an output's
// fixed delay, not match it: the (already averaged) value is adopted again only once it has moved this far.
constexpr std::chrono::milliseconds kFixedDelayHysteresis{20};

// One output: its device, its worker and its thread. Destruction order matters: the thread is declared
// last so it is stopped and joined first (finding 9), before the worker and device go away.
struct Output {
  std::shared_ptr<OutputChannel> channel;
  std::unique_ptr<device::OutputDevice> device;
  std::unique_ptr<OutputWorker> worker;
  OutputSettings settings;
  Duration backoff{};
  TimePoint next_attempt{};
  std::vector<std::pair<std::uint64_t, std::shared_ptr<const std::vector<float>>>> probes;  // keep-alive
  std::uint64_t probe_seq = 0;
  std::int64_t fixed_delay_used_ns = 0;  // the channel's fixed delay as adopted into the schedule
  std::jthread thread;

  void stop_thread() {
    if (thread.joinable()) {
      thread.request_stop();
      worker->wake();
      thread.join();
    }
  }
  ~Output() {
    stop_thread();
    if (channel) channel->retired.store(true, std::memory_order_release);
    if (device) device->close();
  }
};

}  // namespace

class Engine::Impl {
 public:
  Impl(EngineConfig config, util::Clock& clock)
      : config_(config),
        clock_(clock),
        ring_(config.ring_capacity, kInternalChannels),
        ingest_(ring_, schedule_, clock, config.ingest_lead, sync::IngestControllerConfig{}),
        sync_(schedule_, clock, config.controller) {
    publish_schedule();
  }

  ~Impl() { stop(); }

  void start() {
    const std::lock_guard lock(mutex_);
    if (running_) return;
    running_ = true;
    origin_ = clock_.now();
    publish_schedule_locked();
    if (config_.deterministic) return;
    ingest_thread_ =
        std::jthread([this](const std::stop_token& st) { ingest_.run(st, config_.device_period); });
    sync_thread_ = std::jthread([this](const std::stop_token& st) { sync_.run(st, config_.sync_period); });
    supervisor_thread_ = std::jthread([this](const std::stop_token& st) { supervise_loop(st); });
    for (auto& [id, out] : outputs_) start_output_thread(*out);
  }

  void stop() {
    {
      const std::lock_guard lock(mutex_);
      running_ = false;
      for (auto& [id, out] : outputs_) out->stop_thread();
    }
    stop_thread(supervisor_thread_, [] {});
    stop_thread(ingest_thread_, [this] { ingest_.wake(); });
    stop_thread(sync_thread_, [this] { sync_.wake(); });
    drain_retired_sources();
  }

  void step() {
    const std::lock_guard lock(mutex_);
    if (!running_) return;
    const TimePoint now = clock_.now();
    supervise_locked(now);
    ingest_.tick(Duration{0});
    for (auto& [id, out] : outputs_) out->worker->step(Duration{0});
    if (now >= next_sync_) {
      sync_.tick();
      next_sync_ = now + config_.sync_period;
    }
  }

  Status set_source_checked(std::unique_ptr<source::AudioSource> src) {
    drain_retired_sources();
    const std::string name = src ? src->info().name : std::string{};
    auto s = ingest_.offer(std::move(src));
    if (s) {
      const std::lock_guard lock(mutex_);
      source_name_ = name;
    }
    return s;
  }

  Status add_output(std::unique_ptr<device::OutputDevice> dev, const OutputSettings& settings) {
    if (!dev) return Error{ErrorCode::kInvalidArgument, "no device"};
    if (settings.downstream_latency < Duration{0} ||
        settings.downstream_latency > sync::kMaxDownstreamLatency) {
      return Error{ErrorCode::kOutOfRange, "downstream latency must be within 0..2000 ms"};
    }
    if (auto v = dsp::validate(settings.params.mix); !v) return v;
    if (auto v = dsp::validate(settings.params.crossover); !v) return v;
    const DeviceId id = dev->info().id;
    {
      const std::lock_guard lock(mutex_);
      if (outputs_.contains(id)) return Error{ErrorCode::kAlreadyExists, "output already in the group"};
    }
    // Build and open everything off the audio path.
    auto out = std::make_unique<Output>();
    out->settings = settings;
    out->settings.params.master_gain = master_gain_;
    out->settings.params.group_eq = group_eq_.eq;
    out->settings.params.group_eq_bypass = group_eq_.bypass;
    out->channel = std::make_shared<OutputChannel>(id, dev->info().name, settings.downstream_latency,
                                                   out->settings.params);
    out->device = std::move(dev);
    out->worker =
        std::make_unique<OutputWorker>(*out->device, out->channel, ring_, schedule_, clock_, worker_config());
    if (auto s = out->worker->open(); !s) return s;
    out->backoff = config_.reconnect_backoff_min;

    const std::lock_guard lock(mutex_);
    if (!sync_.add(out->channel)) return Error{ErrorCode::kBusy, "sync hand-over queue full; retry"};
    Output& ref = *out;
    outputs_.emplace(id, std::move(out));
    refresh_solo_locked();
    publish_schedule_locked();
    if (running_ && !config_.deterministic) start_output_thread(ref);
    return ok_status();
  }

  Status remove_output(const DeviceId& id) {
    std::unique_ptr<Output> out;
    {
      const std::lock_guard lock(mutex_);
      const auto it = outputs_.find(id);
      if (it == outputs_.end()) return Error{ErrorCode::kNotFound, "no such output"};
      out = std::move(it->second);
      outputs_.erase(it);
      refresh_solo_locked();  // the soloed output leaving lets the others play again
      publish_schedule_locked();
    }
    out.reset();  // stops and joins the thread, then closes the device
    return ok_status();
  }

  Status set_params(const DeviceId& id, const dsp::ChainParams& params) {
    if (!Gain::is_valid_linear(params.gain)) return Error{ErrorCode::kOutOfRange, "gain must be 0..4"};
    if (auto v = dsp::validate(params.eq); !v) return v;
    if (auto v = dsp::validate(params.mix); !v) return v;
    if (auto v = dsp::validate(params.crossover); !v) return v;
    const std::lock_guard lock(mutex_);
    const auto it = outputs_.find(id);
    if (it == outputs_.end()) return Error{ErrorCode::kNotFound, "no such output"};
    it->second->settings.params = params;
    it->second->settings.params.master_gain = master_gain_;
    it->second->settings.params.group_eq = group_eq_.eq;
    it->second->settings.params.group_eq_bypass = group_eq_.bypass;
    it->second->settings.params.solo_active = any_solo_locked();
    it->second->channel->params.publish(it->second->settings.params);
    refresh_solo_locked();
    return ok_status();
  }

  Status set_master_gain(float gain) {
    if (!Gain::is_valid_linear(gain)) return Error{ErrorCode::kOutOfRange, "gain must be 0..4"};
    const std::lock_guard lock(mutex_);
    master_gain_ = gain;
    for (auto& [id, out] : outputs_) {
      out->settings.params.master_gain = gain;
      out->channel->params.publish(out->settings.params);
    }
    return ok_status();
  }

  Status set_group_eq(const GroupEq& eq) {
    if (auto v = dsp::validate(eq.eq); !v) return v;
    const std::lock_guard lock(mutex_);
    group_eq_ = eq;
    for (auto& [id, out] : outputs_) {
      out->settings.params.group_eq = eq.eq;
      out->settings.params.group_eq_bypass = eq.bypass;
      out->channel->params.publish(out->settings.params);
    }
    return ok_status();
  }

  GroupEq group_eq() const {
    const std::lock_guard lock(mutex_);
    return group_eq_;
  }

  Status schedule_probe(const DeviceId& id, std::shared_ptr<const std::vector<float>> signal, double position,
                        float gain) {
    if (!signal || signal->size() < 2) return Error{ErrorCode::kInvalidArgument, "empty probe"};
    if (!(gain >= 0.0F && gain <= 1.0F)) return Error{ErrorCode::kOutOfRange, "probe gain must be 0..1"};
    const std::lock_guard lock(mutex_);
    const auto it = outputs_.find(id);
    if (it == outputs_.end()) return Error{ErrorCode::kNotFound, "no such output"};
    Output& o = *it->second;
    const std::uint64_t done = o.channel->timing.load().probe_done;
    std::erase_if(o.probes, [&](const auto& p) { return p.first <= done; });
    detail::ProbeCommand cmd{signal->data(), signal->size(), position, gain, ++o.probe_seq};
    o.probes.emplace_back(cmd.seq, std::move(signal));
    o.channel->probe.publish(cmd);
    return ok_status();
  }

  bool probe_finished(const DeviceId& id) const {
    const std::lock_guard lock(mutex_);
    const auto it = outputs_.find(id);
    if (it == outputs_.end()) return true;
    return it->second->channel->timing.load().probe_done >= it->second->probe_seq;
  }

  float master_gain() const {
    const std::lock_guard lock(mutex_);
    return master_gain_;
  }

  std::optional<dsp::ScopeBlock> scope(const DeviceId& id) const {
    const std::lock_guard lock(mutex_);
    const auto it = outputs_.find(id);
    if (it == outputs_.end()) return std::nullopt;
    return it->second->channel->scope.load();
  }

  void set_resampler_quality(dsp::ResamplerQuality q) {
    const std::lock_guard lock(mutex_);
    config_.quality = q;
  }

  Status set_downstream_latency(const DeviceId& id, Duration latency) {
    if (latency < Duration{0} || latency > sync::kMaxDownstreamLatency) {
      return Error{ErrorCode::kOutOfRange, "latency must be within 0..2000 ms"};
    }
    const std::lock_guard lock(mutex_);
    const auto it = outputs_.find(id);
    if (it == outputs_.end()) return Error{ErrorCode::kNotFound, "no such output"};
    it->second->settings.downstream_latency = latency;
    it->second->channel->latency_ns.store(latency.count(), std::memory_order_relaxed);
    publish_schedule_locked();
    return ok_status();
  }

  Status set_latency_mode(sync::LatencyMode mode, std::optional<Duration> custom) {
    const std::lock_guard lock(mutex_);
    const auto g = sync::group_latency(latencies_locked(), mode, custom);
    if (!g) return g.error();
    config_.latency_mode = mode;
    config_.custom_latency = custom;
    publish_schedule_locked();
    return ok_status();
  }

  EngineStatus status() const {
    const std::lock_guard lock(mutex_);
    EngineStatus s;
    s.running = running_;
    s.group_latency = Duration{schedule_.load().group_latency_ns};
    s.latency_mode = config_.latency_mode;
    const auto ing = ingest_.status();
    s.ring_fill_ms = ing.fill_ms;
    s.ingest_trim_ppm = ing.trim * 1e6;
    s.source_active = ing.active;
    s.source_name = source_name_;
    s.outputs = outputs_.size();
    return s;
  }

  static OutputStatus describe(const Output& o) {
    OutputStatus s;
    const OutputChannel& ch = *o.channel;
    s.id = ch.id;
    s.name = ch.name;
    s.state = ch.state.load(std::memory_order_acquire);
    const auto sync_status = ch.sync_status.load();
    s.sync_error_ms = sync_status.error_ms;
    s.trim_ppm = sync_status.trim * 1e6;
    s.resyncs = sync_status.resyncs;
    const auto t = ch.timing.load();
    const std::uint32_t rate = ch.device_rate.load(std::memory_order_relaxed);
    s.queued_ms = rate == 0 ? 0.0 : static_cast<double>(t.queued) * 1000.0 / rate;
    s.xruns = t.xruns;
    s.dll_locked = t.locked;
    s.reconnects = ch.reconnects.load(std::memory_order_relaxed);
    s.downstream_latency = Duration{ch.latency_ns.load(std::memory_order_relaxed)};
    s.device_rate = SampleRate{rate};
    s.params = o.settings.params;
    s.meter = ch.meter.load();
    return s;
  }

  std::vector<OutputStatus> outputs() const {
    const std::lock_guard lock(mutex_);
    std::vector<OutputStatus> v;
    for (const auto& [id, out] : outputs_) v.push_back(describe(*out));
    return v;
  }

  std::optional<OutputStatus> output(const DeviceId& id) const {
    const std::lock_guard lock(mutex_);
    const auto it = outputs_.find(id);
    if (it == outputs_.end()) return std::nullopt;
    return describe(*it->second);
  }

  sync::Schedule schedule() const { return detail::to_schedule(schedule_.load()); }
  const EngineConfig& config() const noexcept { return config_; }

  std::size_t thread_count() const {
    const std::lock_guard lock(mutex_);
    std::size_t n = 0;
    for (const auto* t : {&ingest_thread_, &sync_thread_, &supervisor_thread_}) n += t->joinable() ? 1 : 0;
    for (const auto& [id, out] : outputs_) n += out->thread.joinable() ? 1 : 0;
    return n;
  }

 private:
  detail::WorkerConfig worker_config() const {
    detail::WorkerConfig w;
    w.period = config_.device_period;
    w.buffer_target = sync::policy_for(config_.latency_mode).buffer_target;
    w.lost_timeout = config_.lost_timeout;
    w.crossfade = config_.crossfade;
    w.quality = config_.quality;
    w.dll = config_.dll;
    w.ring_capacity = ring_.capacity();
    return w;
  }

  bool any_solo_locked() const {
    return std::any_of(outputs_.begin(), outputs_.end(),
                       [](const auto& o) { return o.second->settings.params.solo; });
  }

  // Tells every output whether some output is soloed; only those for which that changed are republished.
  void refresh_solo_locked() {
    const bool any = any_solo_locked();
    for (auto& [id, out] : outputs_) {
      if (out->settings.params.solo_active == any) continue;
      out->settings.params.solo_active = any;
      out->channel->params.publish(out->settings.params);
    }
  }

  void start_output_thread(Output& out) {
    OutputWorker* w = out.worker.get();
    out.thread = std::jthread([this, w](const std::stop_token& st) {
      thread_started(ThreadRole::kOutput);
      w->run(st);
    });
  }

  void thread_started(ThreadRole role) const {
    if (config_.on_thread_start) config_.on_thread_start(role);
  }

  template <typename Wake>
  static void stop_thread(std::jthread& t, Wake wake) {
    if (!t.joinable()) return;
    t.request_stop();
    wake();
    t.join();
  }

  // Each output's latency for the schedule: what the speaker adds (measured or estimated) plus the fixed
  // delay inside the host it cannot fill (a sound server's graph, where a backend has one). Without the
  // second part an output whose fixed delay exceeds the margin is asked to play audio that has not arrived
  // yet.
  std::vector<Duration> latencies_locked() const {
    std::vector<Duration> v;
    for (const auto& [id, out] : outputs_) {
      v.push_back(std::min(out->settings.downstream_latency + Duration{out->fixed_delay_used_ns},
                           sync::kMaxDownstreamLatency));
    }
    return v;
  }

  // Adopts a changed fixed delay into the schedule. Found on real Bluetooth speakers: following the
  // reported value closely moved the whole group several times a second.
  void track_fixed_delays_locked() {
    bool changed = false;
    const auto limit = std::chrono::duration_cast<Duration>(kFixedDelayHysteresis).count();
    for (auto& [id, out] : outputs_) {
      const std::int64_t live = out->channel->fixed_delay_ns.load(std::memory_order_relaxed);
      if (std::abs(live - out->fixed_delay_used_ns) > limit) {
        out->fixed_delay_used_ns = live;
        changed = true;
      }
    }
    if (changed) publish_schedule_locked();
  }

  void publish_schedule() {
    const std::lock_guard lock(mutex_);
    publish_schedule_locked();
  }

  void publish_schedule_locked() {
    auto g = sync::group_latency(latencies_locked(), config_.latency_mode, config_.custom_latency);
    if (!g) {  // e.g. a custom latency a newly added slow device no longer fits: fall back to Safe
      g = sync::group_latency(latencies_locked(), sync::LatencyMode::kSafe);
    }
    ScheduleState s;
    s.started = running_;
    s.origin_ns = origin_.time_since_epoch().count();
    s.group_latency_ns = g ? g->count() : 0;
    schedule_.store(s);
  }

  // Reopens Lost outputs with exponential backoff. Called with mutex_ held.
  void supervise_locked(TimePoint now) {
    track_fixed_delays_locked();
    for (auto& [id, out] : outputs_) {
      if (!out->worker->parked()) {
        // Only a device that made it back into sync earns a fresh backoff; one that keeps failing right
        // after reopening keeps backing off.
        if (out->channel->state.load(std::memory_order_acquire) == OutputState::kLocked) {
          out->backoff = config_.reconnect_backoff_min;
        }
        continue;
      }
      if (out->next_attempt == TimePoint{}) out->next_attempt = now + out->backoff;
      if (now < out->next_attempt) continue;
      out->device->close();
      // Every attempt doubles the wait, successful or not, until the device gets back into sync.
      out->backoff = std::min(out->backoff * 2, config_.reconnect_backoff_max);
      if (out->worker->open()) {
        out->channel->reconnects.fetch_add(1, std::memory_order_relaxed);
        out->next_attempt = TimePoint{};
        out->worker->resume();
      } else {
        out->channel->state.store(OutputState::kLost, std::memory_order_release);
        out->next_attempt = now + out->backoff;
      }
    }
  }

  void supervise_loop(const std::stop_token& st) {
    auto waiter = clock_.make_waiter();
    const std::stop_callback on_stop(st, [&] { waiter->notify(); });
    while (!st.stop_requested()) {
      {
        const std::lock_guard lock(mutex_);
        supervise_locked(clock_.now());
      }
      drain_retired_sources();
      waiter->wait_until(clock_.now() + std::chrono::milliseconds(50));
    }
  }

  void drain_retired_sources() {
    const std::lock_guard lock(retired_mutex_);
    while (ingest_.take_retired()) {
    }
  }

  EngineConfig config_;
  util::Clock& clock_;
  timeline::TimelineRing ring_;
  util::SeqLock<ScheduleState> schedule_;
  detail::IngestWorker ingest_;
  detail::SyncWorker sync_;
  mutable std::mutex mutex_;  // control-side state; never taken by audio threads
  std::mutex retired_mutex_;  // single consumer for the retired-source queue
  std::map<DeviceId, std::unique_ptr<Output>> outputs_;
  bool running_ = false;
  TimePoint origin_{};
  TimePoint next_sync_{};
  float master_gain_ = 1.0F;
  GroupEq group_eq_{};
  std::string source_name_;
  std::jthread ingest_thread_;
  std::jthread sync_thread_;
  std::jthread supervisor_thread_;
};

Engine::Engine(EngineConfig config, util::Clock& clock) : impl_(std::make_unique<Impl>(config, clock)) {}
Engine::~Engine() = default;
void Engine::start() { impl_->start(); }
void Engine::stop() { impl_->stop(); }
void Engine::step() { impl_->step(); }
void Engine::set_source(std::unique_ptr<source::AudioSource> src) {
  (void)impl_->set_source_checked(std::move(src));
}
Status Engine::add_output(std::unique_ptr<device::OutputDevice> d, const OutputSettings& s) {
  return impl_->add_output(std::move(d), s);
}
Status Engine::remove_output(const DeviceId& id) { return impl_->remove_output(id); }
Status Engine::set_params(const DeviceId& id, const dsp::ChainParams& p) { return impl_->set_params(id, p); }
Status Engine::set_downstream_latency(const DeviceId& id, Duration l) {
  return impl_->set_downstream_latency(id, l);
}
Status Engine::set_latency_mode(sync::LatencyMode m, std::optional<Duration> c) {
  return impl_->set_latency_mode(m, c);
}
Status Engine::set_master_gain(float g) { return impl_->set_master_gain(g); }
void Engine::set_resampler_quality(dsp::ResamplerQuality q) { impl_->set_resampler_quality(q); }
Status Engine::schedule_probe(const DeviceId& id, std::shared_ptr<const std::vector<float>> s, double pos,
                              float g) {
  return impl_->schedule_probe(id, std::move(s), pos, g);
}
bool Engine::probe_finished(const DeviceId& id) const { return impl_->probe_finished(id); }
float Engine::master_gain() const { return impl_->master_gain(); }
Status Engine::set_group_eq(const GroupEq& eq) { return impl_->set_group_eq(eq); }
GroupEq Engine::group_eq() const { return impl_->group_eq(); }
std::optional<dsp::ScopeBlock> Engine::scope(const DeviceId& id) const { return impl_->scope(id); }
EngineStatus Engine::status() const { return impl_->status(); }
std::vector<OutputStatus> Engine::outputs() const { return impl_->outputs(); }
std::optional<OutputStatus> Engine::output(const DeviceId& id) const { return impl_->output(id); }
sync::Schedule Engine::schedule() const { return impl_->schedule(); }
const EngineConfig& Engine::config() const noexcept { return impl_->config(); }
std::size_t Engine::thread_count() const { return impl_->thread_count(); }

}  // namespace huysync::engine
