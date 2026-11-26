// Engine: what is done to outputs. The life cycle is in engine.cpp.
#include <algorithm>

#include "engine_impl.hpp"

namespace huysync::engine {

namespace {

using detail::OutputChannel;
using detail::OutputWorker;

OutputStatus describe(const detail::Output& o) {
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

}  // namespace

Result<std::unique_ptr<detail::Output>> Engine::Impl::prepare_output(
    std::unique_ptr<device::OutputDevice> dev, const OutputSettings& settings) {
  if (!dev) return Error{ErrorCode::kInvalidArgument, "no device"};
  if (settings.downstream_latency < Duration{0} ||
      settings.downstream_latency > sync::kMaxDownstreamLatency) {
    return Error{ErrorCode::kOutOfRange, "downstream latency must be within 0..2000 ms"};
  }
  if (auto v = dsp::validate(settings.params.mix); !v) return v.error();
  if (auto v = dsp::validate(settings.params.crossover); !v) return v.error();
  const DeviceId id = dev->info().id;
  {
    const std::lock_guard lock(mutex_);
    if (outputs_.contains(id)) return Error{ErrorCode::kAlreadyExists, "output already in the group"};
  }
  // Built on the control thread: the group's gain, equaliser and compressor are the control thread's to
  // read. Opening it (the slow part) may then happen anywhere, off the audio path.
  auto out = std::make_unique<Output>();
  out->settings = settings;
  out->settings.params.master_gain = master_gain_;
  out->settings.params.group_eq = group_eq_.eq;
  out->settings.params.group_eq_bypass = group_eq_.bypass;
  out->settings.params.compressor = compressor_;
  out->channel = std::make_shared<OutputChannel>(id, dev->info().name, settings.downstream_latency,
                                                 out->settings.params);
  const bool bluetooth = dev->info().kind == device::DeviceKind::kBluetooth;
  out->device = std::move(dev);
  const detail::WorkerConfig wc = worker_config(bluetooth);
  out->fill_target = wc.buffer_target;
  out->bluetooth = bluetooth;
  out->worker = std::make_unique<OutputWorker>(*out->device, out->channel, ring_, schedule_, clock_, wc);
  out->backoff = config_.reconnect_backoff_min;
  return out;
}

Status Engine::Impl::commit_output(std::unique_ptr<detail::Output> out) {
  if (!out || !out->device) return Error{ErrorCode::kInvalidArgument, "no output"};
  const DeviceId id = out->device->info().id;
  const std::lock_guard lock(mutex_);
  if (outputs_.contains(id)) return Error{ErrorCode::kAlreadyExists, "output already in the group"};
  if (!sync_.add(out->channel)) return Error{ErrorCode::kBusy, "sync hand-over queue full; retry"};
  Output& ref = *out;
  outputs_.emplace(id, std::move(out));
  refresh_solo_locked();
  publish_schedule_locked();
  if (running_ && !config_.deterministic) start_output_thread(ref);
  return ok_status();
}

Status Engine::Impl::add_output(std::unique_ptr<device::OutputDevice> dev, const OutputSettings& settings) {
  auto out = prepare_output(std::move(dev), settings);
  if (!out) return out.error();
  if (auto s = out.value()->worker->open(); !s) return s;
  return commit_output(std::move(out).value());
}

Status Engine::Impl::remove_output(const DeviceId& id) {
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

// The backoff exists for a device nobody has heard from. One its provider has just reported back is tried
// at once, and from the shortest wait again.
Status Engine::Impl::retry_output(const DeviceId& id) {
  const std::lock_guard lock(mutex_);
  const auto it = outputs_.find(id);
  if (it == outputs_.end()) return Error{ErrorCode::kNotFound, "no such output"};
  Output& o = *it->second;
  if (!o.worker->parked()) return ok_status();
  o.backoff = config_.reconnect_backoff_min;
  o.next_attempt = clock_.now();
  return ok_status();
}

Status Engine::Impl::set_params(const DeviceId& id, const dsp::ChainParams& params) {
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
  it->second->settings.params.compressor = compressor_;
  it->second->settings.params.solo_active = any_solo_locked();
  it->second->channel->params.publish(it->second->settings.params);
  refresh_solo_locked();
  return ok_status();
}

Status Engine::Impl::set_master_gain(float gain) {
  if (!Gain::is_valid_linear(gain)) return Error{ErrorCode::kOutOfRange, "gain must be 0..4"};
  const std::lock_guard lock(mutex_);
  master_gain_ = gain;
  for (auto& [id, out] : outputs_) {
    out->settings.params.master_gain = gain;
    out->channel->params.publish(out->settings.params);
  }
  return ok_status();
}

Status Engine::Impl::set_group_eq(const GroupEq& eq) {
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

GroupEq Engine::Impl::group_eq() const {
  const std::lock_guard lock(mutex_);
  return group_eq_;
}

Status Engine::Impl::set_compressor(const dsp::CompressorSettings& c) {
  if (auto v = dsp::validate(c); !v) return v;
  const std::lock_guard lock(mutex_);
  compressor_ = c;
  for (auto& [id, out] : outputs_) {
    out->settings.params.compressor = c;
    out->channel->params.publish(out->settings.params);
  }
  return ok_status();
}

Status Engine::Impl::set_loudness(const dsp::LoudnessSettings& l) {
  if (auto v = dsp::validate(l); !v) return v;
  const std::lock_guard lock(mutex_);
  loudness_ = l;
  ingest_.set_loudness(l);
  return ok_status();
}

Status Engine::Impl::set_voice(const dsp::VoiceSettings& v) {
  if (auto s = dsp::validate(v); !s) return s;
  const std::lock_guard lock(mutex_);
  voice_ = v;
  ingest_.set_voice(v);
  return ok_status();
}

dsp::VoiceSettings Engine::Impl::voice() const {
  const std::lock_guard lock(mutex_);
  return voice_;
}

dsp::CompressorSettings Engine::Impl::compressor() const {
  const std::lock_guard lock(mutex_);
  return compressor_;
}

Status Engine::Impl::schedule_probe(const DeviceId& id, std::shared_ptr<const std::vector<float>> signal,
                                    double position, float gain, std::uint8_t channels) {
  if (!signal || signal->size() < 2) return Error{ErrorCode::kInvalidArgument, "empty probe"};
  if (channels == 0 || channels > 3) return Error{ErrorCode::kInvalidArgument, "probe channels must be 1..3"};
  if (!(gain >= 0.0F && gain <= 1.0F)) return Error{ErrorCode::kOutOfRange, "probe gain must be 0..1"};
  const std::lock_guard lock(mutex_);
  const auto it = outputs_.find(id);
  if (it == outputs_.end()) return Error{ErrorCode::kNotFound, "no such output"};
  Output& o = *it->second;
  const std::uint64_t done = o.channel->timing.load().probe_done;
  std::erase_if(o.probes, [&](const auto& p) { return p.first <= done; });
  detail::ProbeCommand cmd{signal->data(), signal->size(), position, gain, ++o.probe_seq, channels};
  o.probes.emplace_back(cmd.seq, std::move(signal));
  o.channel->probe.publish(cmd);
  return ok_status();
}

bool Engine::Impl::probe_finished(const DeviceId& id) const {
  const std::lock_guard lock(mutex_);
  const auto it = outputs_.find(id);
  if (it == outputs_.end()) return true;
  return it->second->channel->timing.load().probe_done >= it->second->probe_seq;
}

float Engine::Impl::master_gain() const {
  const std::lock_guard lock(mutex_);
  return master_gain_;
}

std::optional<dsp::ScopeBlock> Engine::Impl::scope(const DeviceId& id) const {
  const std::lock_guard lock(mutex_);
  const auto it = outputs_.find(id);
  if (it == outputs_.end()) return std::nullopt;
  return it->second->channel->scope.load();
}

void Engine::Impl::set_resampler_quality(dsp::ResamplerQuality q) {
  const std::lock_guard lock(mutex_);
  config_.quality = q;
}

Status Engine::Impl::set_downstream_latency(const DeviceId& id, Duration latency) {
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

Status Engine::Impl::set_latency_mode(sync::LatencyMode mode, std::optional<Duration> custom) {
  const std::lock_guard lock(mutex_);
  const auto g = sync::group_latency(latencies_locked(), mode, custom);
  if (!g) return g.error();
  config_.latency_mode = mode;
  config_.custom_latency = custom;
  publish_schedule_locked();
  return ok_status();
}

EngineStatus Engine::Impl::status() const {
  const std::lock_guard lock(mutex_);
  EngineStatus s;
  s.running = running_;
  s.group_latency = Duration{schedule_.load().group_latency_ns};
  s.latency_mode = config_.latency_mode;
  const auto ing = ingest_.status();
  s.ring_fill_ms = ing.fill_ms;
  s.ingest_trim_ppm = ing.trim * 1e6;
  s.loudness = loudness_;
  s.loudness_lufs = ing.loudness_lufs;
  s.loudness_gain_db = ing.loudness_gain_db;
  s.source_active = ing.active;
  if (ing.anchored) s.source_anchor = ing.anchor;
  s.source_name = source_name_;
  s.outputs = outputs_.size();
  return s;
}

std::vector<OutputStatus> Engine::Impl::outputs() const {
  const std::lock_guard lock(mutex_);
  std::vector<OutputStatus> v;
  for (const auto& [id, out] : outputs_) v.push_back(describe(*out));
  return v;
}

std::optional<OutputStatus> Engine::Impl::output(const DeviceId& id) const {
  const std::lock_guard lock(mutex_);
  const auto it = outputs_.find(id);
  if (it == outputs_.end()) return std::nullopt;
  return describe(*it->second);
}

std::size_t Engine::Impl::thread_count() const {
  const std::lock_guard lock(mutex_);
  std::size_t n = 0;
  for (const auto* t : {&ingest_thread_, &sync_thread_, &supervisor_thread_}) n += t->joinable() ? 1 : 0;
  for (const auto& [id, out] : outputs_) n += out->thread.joinable() ? 1 : 0;
  return n;
}

detail::WorkerConfig Engine::Impl::worker_config(bool bluetooth) const {
  detail::WorkerConfig w;
  w.fade_in = config_.fade_in;
  w.period = config_.device_period;
  w.buffer_target = sync::buffer_target_for(config_.latency_mode, bluetooth);
  w.lost_timeout = config_.lost_timeout;
  w.crossfade = config_.crossfade;
  w.quality = config_.quality;
  w.dll = config_.dll;
  w.ring_capacity = ring_.capacity();
  return w;
}

bool Engine::Impl::any_solo_locked() const {
  return std::any_of(outputs_.begin(), outputs_.end(),
                     [](const auto& o) { return o.second->settings.params.solo; });
}

void Engine::Impl::refresh_solo_locked() {
  const bool any = any_solo_locked();
  for (auto& [id, out] : outputs_) {
    if (out->settings.params.solo_active == any) continue;
    out->settings.params.solo_active = any;
    out->channel->params.publish(out->settings.params);
  }
}

}  // namespace huysync::engine
