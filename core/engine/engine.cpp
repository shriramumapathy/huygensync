#include "huysync/engine/engine.hpp"

#include <algorithm>
#include <cstdlib>

#include "engine_impl.hpp"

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

using detail::OutputWorker;
using detail::ScheduleState;

// Every change of the schedule moves the whole group, and the group latency only has to cover an output's
// fixed delay, not match it: the (already averaged) value is adopted again only once it has moved this far.
constexpr std::chrono::milliseconds kFixedDelayHysteresis{20};
// When the group latency has to grow while playing, it grows by this much more than needed, so a delay
// creeping up does not move the group again and again.
constexpr std::chrono::milliseconds kGrowMargin{20};

template <typename Wake>
void stop_thread(std::jthread& t, Wake wake) {
  if (!t.joinable()) return;
  t.request_stop();
  wake();
  t.join();
}

}  // namespace

void detail::Output::stop_thread() {
  if (thread.joinable()) {
    thread.request_stop();
    worker->wake();
    thread.join();
  }
}

detail::Output::~Output() {
  stop_thread();
  if (channel) channel->retired.store(true, std::memory_order_release);
  if (device) device->close();
}

Engine::Impl::Impl(EngineConfig config, util::Clock& clock)
    : config_(config),
      clock_(clock),
      ring_(config.ring_capacity, kInternalChannels),
      ingest_(ring_, schedule_, clock, config.ingest_lead, sync::IngestControllerConfig{}),
      sync_(schedule_, clock, config.controller) {
  publish_schedule();
}

Engine::Impl::~Impl() { stop(); }

void Engine::Impl::start() {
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

void Engine::Impl::stop() {
  {
    const std::lock_guard lock(mutex_);
    running_ = false;
    for (auto& [id, out] : outputs_) out->stop_thread();
  }
  engine::stop_thread(supervisor_thread_, [] {});
  stop_thread(ingest_thread_, [this] { ingest_.wake(); });
  stop_thread(sync_thread_, [this] { sync_.wake(); });
  drain_retired_sources();
}

void Engine::Impl::close_outputs() {
  const std::lock_guard lock(mutex_);
  for (auto& [id, out] : outputs_) {
    out->stop_thread();
    if (out->device) out->device->close();
  }
}

void Engine::Impl::step() {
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

Status Engine::Impl::set_source_checked(std::unique_ptr<source::AudioSource> src) {
  drain_retired_sources();
  const std::string name = src ? src->info().name : std::string{};
  auto s = ingest_.offer(std::move(src));
  if (s) {
    const std::lock_guard lock(mutex_);
    source_name_ = name;
  }
  return s;
}

void Engine::Impl::start_output_thread(Output& out) {
  OutputWorker* w = out.worker.get();
  out.thread = std::jthread([this, w](const std::stop_token& st) {
    thread_started(ThreadRole::kOutput);
    w->run(st);
  });
}

void Engine::Impl::thread_started(ThreadRole role) const {
  if (config_.on_thread_start) config_.on_thread_start(role);
}

std::vector<Duration> Engine::Impl::latencies_locked() const {
  std::vector<Duration> v;
  for (const auto& [id, out] : outputs_) {
    // An output that keeps more queued than the policy's target needs that much more time: what it keeps
    // (fixed when it joined) or what the mode now asks of its kind, whichever is more. The second makes G
    // the same whether the mode was chosen before the outputs joined or after (a restart reproduces it).
    const Duration fill =
        std::max(out->fill_target, sync::buffer_target_for(config_.latency_mode, out->bluetooth));
    const Duration extra = std::max(Duration{0}, fill - sync::policy_for(config_.latency_mode).buffer_target);
    v.push_back(std::min(out->settings.downstream_latency + Duration{out->fixed_delay_used_ns} + extra,
                         sync::kMaxDownstreamLatency));
  }
  return v;
}

void Engine::Impl::track_fixed_delays_locked() {
  bool changed = false;
  const auto limit = std::chrono::duration_cast<Duration>(kFixedDelayHysteresis).count();
  for (auto& [id, out] : outputs_) {
    const std::int64_t live = out->channel->fixed_delay_ns.load(std::memory_order_relaxed);
    if (std::abs(live - out->fixed_delay_used_ns) > limit) {
      out->fixed_delay_used_ns = live;
      changed = true;
    }
  }
  if (changed) publish_schedule_locked(true);
}

void Engine::Impl::publish_schedule() {
  const std::lock_guard lock(mutex_);
  publish_schedule_locked();
}

void Engine::Impl::publish_schedule_locked(bool grow_only) {
  auto g = sync::group_latency(latencies_locked(), config_.latency_mode, config_.custom_latency);
  if (!g) {  // e.g. a custom latency a newly added slow device no longer fits: fall back to Safe
    g = sync::group_latency(latencies_locked(), sync::LatencyMode::kSafe);
  }
  std::int64_t g_ns = g ? g->count() : 0;
  if (grow_only) {
    const std::int64_t current = schedule_.load().group_latency_ns;
    if (g_ns <= current) return;
    g_ns = std::min<std::int64_t>(g_ns + Duration{kGrowMargin}.count(),
                                  Duration{sync::kMaxGroupLatency}.count());
  }
  ScheduleState s;
  s.started = running_;
  s.origin_ns = origin_.time_since_epoch().count();
  s.group_latency_ns = g_ns;
  schedule_.store(s);
}

void Engine::Impl::supervise_locked(TimePoint now) {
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

void Engine::Impl::supervise_loop(const std::stop_token& st) {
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

void Engine::Impl::drain_retired_sources() {
  const std::lock_guard lock(retired_mutex_);
  while (ingest_.take_retired()) {
  }
}

Engine::Engine(EngineConfig config, util::Clock& clock) : impl_(std::make_unique<Impl>(config, clock)) {}
Engine::~Engine() = default;
void Engine::start() { impl_->start(); }
void Engine::stop() { impl_->stop(); }
void Engine::close_outputs() { impl_->close_outputs(); }
void Engine::step() { impl_->step(); }
void Engine::set_source(std::unique_ptr<source::AudioSource> src) {
  (void)impl_->set_source_checked(std::move(src));
}
PreparedOutput::PreparedOutput() = default;
PreparedOutput::PreparedOutput(std::unique_ptr<State> state) : state_(std::move(state)) {}
PreparedOutput::~PreparedOutput() = default;
PreparedOutput::PreparedOutput(PreparedOutput&&) noexcept = default;
PreparedOutput& PreparedOutput::operator=(PreparedOutput&&) noexcept = default;
Status PreparedOutput::open() {
  if (!state_ || !state_->out) return Error{ErrorCode::kInvalidArgument, "no output"};
  if (state_->opened) return ok_status();
  if (auto s = state_->out->worker->open(); !s) return s;
  state_->opened = true;
  return ok_status();
}
DeviceId PreparedOutput::id() const {
  return state_ && state_->out && state_->out->device ? state_->out->device->info().id : DeviceId{};
}
Status Engine::add_output(std::unique_ptr<device::OutputDevice> d, const OutputSettings& s) {
  return impl_->add_output(std::move(d), s);
}
Result<PreparedOutput> Engine::prepare_output(std::unique_ptr<device::OutputDevice> d,
                                              const OutputSettings& s) {
  auto out = impl_->prepare_output(std::move(d), s);
  if (!out) return out.error();
  auto state = std::make_unique<PreparedOutput::State>();
  state->out = std::move(out).value();
  return PreparedOutput{std::move(state)};
}
Status Engine::commit_output(PreparedOutput output) {
  if (!output.state_ || !output.state_->out) return Error{ErrorCode::kInvalidArgument, "no output"};
  if (!output.state_->opened) return Error{ErrorCode::kInvalidArgument, "the output was not opened"};
  return impl_->commit_output(std::move(output.state_->out));
}
Status Engine::remove_output(const DeviceId& id) { return impl_->remove_output(id); }
Status Engine::retry_output(const DeviceId& id) { return impl_->retry_output(id); }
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
                              float g, std::uint8_t channels) {
  return impl_->schedule_probe(id, std::move(s), pos, g, channels);
}
bool Engine::probe_finished(const DeviceId& id) const { return impl_->probe_finished(id); }
float Engine::master_gain() const { return impl_->master_gain(); }
Status Engine::set_group_eq(const GroupEq& eq) { return impl_->set_group_eq(eq); }
GroupEq Engine::group_eq() const { return impl_->group_eq(); }
Status Engine::set_compressor(const dsp::CompressorSettings& c) { return impl_->set_compressor(c); }
dsp::CompressorSettings Engine::compressor() const { return impl_->compressor(); }
Status Engine::set_loudness(const dsp::LoudnessSettings& l) { return impl_->set_loudness(l); }
Status Engine::set_voice(const dsp::VoiceSettings& v) { return impl_->set_voice(v); }
dsp::VoiceSettings Engine::voice() const { return impl_->voice(); }
std::optional<dsp::ScopeBlock> Engine::scope(const DeviceId& id) const { return impl_->scope(id); }
EngineStatus Engine::status() const { return impl_->status(); }
std::vector<OutputStatus> Engine::outputs() const { return impl_->outputs(); }
std::optional<OutputStatus> Engine::output(const DeviceId& id) const { return impl_->output(id); }
sync::Schedule Engine::schedule() const { return impl_->schedule(); }
const EngineConfig& Engine::config() const noexcept { return impl_->config(); }
std::size_t Engine::thread_count() const { return impl_->thread_count(); }

}  // namespace huysync::engine
