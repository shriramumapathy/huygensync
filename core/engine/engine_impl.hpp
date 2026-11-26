// Internal: the engine behind its facade. engine.cpp holds the life cycle (threads, the supervisor, the
// schedule); engine_outputs.cpp holds what is done to outputs (add, remove, parameters, status).
// Thread-safety: as Engine. mutex_ guards the control-side state and is never taken by an audio thread.
#pragma once

#include <map>
#include <mutex>
#include <thread>
#include <utility>

#include "huysync/engine/engine.hpp"
#include "huysync/timeline/timeline_ring.hpp"

#include "ingest_worker.hpp"
#include "output_channel.hpp"
#include "output_worker.hpp"
#include "sync_worker.hpp"

namespace huysync::engine {

namespace detail {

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
  Duration fill_target{};                // what its worker keeps queued (set when it joined)
  bool bluetooth = false;                // keeps the deeper buffer
  std::jthread thread;

  Output() = default;
  Output(const Output&) = delete;
  Output& operator=(const Output&) = delete;
  void stop_thread();
  ~Output();
};

}  // namespace detail

class Engine::Impl {
 public:
  Impl(EngineConfig config, util::Clock& clock);
  ~Impl();
  Impl(const Impl&) = delete;
  Impl& operator=(const Impl&) = delete;

  void start();
  void stop();
  void close_outputs();
  void step();
  Status set_source_checked(std::unique_ptr<source::AudioSource> src);

  Status add_output(std::unique_ptr<device::OutputDevice> dev, const OutputSettings& settings);
  Result<std::unique_ptr<detail::Output>> prepare_output(std::unique_ptr<device::OutputDevice> dev,
                                                         const OutputSettings& settings);
  Status commit_output(std::unique_ptr<detail::Output> out);
  Status remove_output(const DeviceId& id);
  Status retry_output(const DeviceId& id);
  Status set_params(const DeviceId& id, const dsp::ChainParams& params);
  Status set_master_gain(float gain);
  Status set_group_eq(const GroupEq& eq);
  [[nodiscard]] GroupEq group_eq() const;
  Status set_compressor(const dsp::CompressorSettings& c);
  [[nodiscard]] dsp::CompressorSettings compressor() const;
  Status set_loudness(const dsp::LoudnessSettings& l);
  Status set_voice(const dsp::VoiceSettings& v);
  dsp::VoiceSettings voice() const;
  Status schedule_probe(const DeviceId& id, std::shared_ptr<const std::vector<float>> signal, double position,
                        float gain, std::uint8_t channels);
  [[nodiscard]] bool probe_finished(const DeviceId& id) const;
  [[nodiscard]] float master_gain() const;
  [[nodiscard]] std::optional<dsp::ScopeBlock> scope(const DeviceId& id) const;
  void set_resampler_quality(dsp::ResamplerQuality q);
  Status set_downstream_latency(const DeviceId& id, Duration latency);
  Status set_latency_mode(sync::LatencyMode mode, std::optional<Duration> custom);

  [[nodiscard]] EngineStatus status() const;
  [[nodiscard]] std::vector<OutputStatus> outputs() const;
  [[nodiscard]] std::optional<OutputStatus> output(const DeviceId& id) const;
  [[nodiscard]] sync::Schedule schedule() const { return detail::to_schedule(schedule_.load()); }
  [[nodiscard]] const EngineConfig& config() const noexcept { return config_; }
  [[nodiscard]] std::size_t thread_count() const;

 private:
  using Output = detail::Output;

  [[nodiscard]] detail::WorkerConfig worker_config(bool bluetooth) const;
  [[nodiscard]] bool any_solo_locked() const;
  // Tells every output whether some output is soloed; only those for which that changed are republished.
  void refresh_solo_locked();
  void start_output_thread(Output& out);
  void thread_started(ThreadRole role) const;
  // Each output's latency for the schedule: what the speaker adds (measured or estimated) plus the fixed
  // delay inside the host it cannot fill (a sound server's graph, where a backend has one). Without the
  // second part an output whose fixed delay exceeds the margin is asked to play audio that has not arrived
  // yet.
  [[nodiscard]] std::vector<Duration> latencies_locked() const;
  // Adopts a changed fixed delay into the schedule. Found on real Bluetooth speakers: following the
  // reported value closely moved the whole group several times a second.
  void track_fixed_delays_locked();
  void publish_schedule();
  // `grow_only`: while playing, a device's delay moving is no reason to move every output (each jump is a
  // resync on all of them): the group latency then only grows, and only when it no longer covers one.
  void publish_schedule_locked(bool grow_only = false);
  // Reopens Lost outputs with exponential backoff. Called with mutex_ held.
  void supervise_locked(TimePoint now);
  void supervise_loop(const std::stop_token& st);
  void drain_retired_sources();

  EngineConfig config_;
  util::Clock& clock_;
  timeline::TimelineRing ring_;
  util::SeqLock<detail::ScheduleState> schedule_;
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
  dsp::CompressorSettings compressor_{};
  dsp::LoudnessSettings loudness_{};
  dsp::VoiceSettings voice_{};
  std::string source_name_;
  std::jthread ingest_thread_;
  std::jthread sync_thread_;
  std::jthread supervisor_thread_;
};

// An output between prepare_output and commit_output. Dropped, the Output closes its device.
struct PreparedOutput::State {
  std::unique_ptr<detail::Output> out;
  bool opened = false;
};

}  // namespace huysync::engine
