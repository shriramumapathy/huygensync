// Engine: owns the timeline, the ingest, sync and supervisor threads and one thread per output.
// Contract:
//   - Outputs are owned objects. add_output() builds and opens one off the audio path and hands it to the
//     engine in one step (or prepare_output / PreparedOutput::open / commit_output, so the open can run
//     on another thread); remove_output() stops and joins its thread before closing the device. Slots are
//     never reused in place (finding 8).
//   - Every frame of the timeline is scheduled for one host time; each output is steered to it (see
//     huysync/sync). Control-side changes reach audio threads through mailboxes only.
//   - In deterministic mode no threads are started: step() runs one tick of every worker, driven by the
//     injected (fake) clock. Tests use this to simulate minutes of playback reproducibly.
// Thread-safety: the public methods are meant for one control thread (the API's command executor) plus
// read-only status queries from any thread. Not real-time safe.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/device/output_device.hpp"
#include "huysync/dsp/loudness.hpp"
#include "huysync/dsp/output_chain.hpp"
#include "huysync/dsp/voice.hpp"
#include "huysync/source/audio_source.hpp"
#include "huysync/sync/delay_locked_loop.hpp"
#include "huysync/sync/schedule.hpp"
#include "huysync/sync/sync_controller.hpp"
#include "huysync/util/clock.hpp"
#include "huysync/util/result.hpp"

namespace huysync::engine {

// Discovered .. Connecting belong to the Bluetooth layer; the engine moves outputs from Opening on.
enum class OutputState : std::uint8_t {
  kDiscovered,
  kPaired,
  kConnecting,
  kOpening,
  kPriming,  // playing muted until within 40 ms of schedule
  kLocked,
  kDegraded,  // playing, error above 5 ms
  kLost,      // write error or wait timeout; reconnecting with backoff
};
std::string_view to_string(OutputState s) noexcept;

enum class ThreadRole : std::uint8_t { kOutput, kIngest, kSync, kSupervisor };

struct EngineConfig {
  Frames ring_capacity{1 << 17};  // 2.7 s at 48 kHz: more than the largest group latency plus lead
  sync::LatencyMode latency_mode = sync::LatencyMode::kBalanced;
  std::optional<Duration> custom_latency;
  dsp::ResamplerQuality quality = dsp::ResamplerQuality::kBalanced;
  Duration device_period = std::chrono::milliseconds(10);
  Duration sync_period = std::chrono::milliseconds(10);
  Duration lost_timeout = std::chrono::milliseconds(500);  // no progress for this long: Lost
  Duration ingest_lead = std::chrono::milliseconds(60);
  Duration crossfade = std::chrono::milliseconds(5);  // hard-resync crossfade
  // An output that starts to play (it joined, or came back after a drop-out) rises to its level over this
  // long. 0: at once, after the 20 ms un-mute ramp. The daemon sets it; tests that decode amplitudes do not.
  Duration fade_in{0};
  Duration reconnect_backoff_min = std::chrono::milliseconds(100);
  Duration reconnect_backoff_max = std::chrono::seconds(2);
  sync::ControllerConfig controller{};
  sync::DllConfig dll{};
  bool deterministic = false;
  // Called at the start of every engine thread, on that thread, before its loop. The daemon uses it to
  // request real-time priority (rtkit); the engine never assumes it got any.
  std::function<void(ThreadRole)> on_thread_start;
};

struct OutputSettings {
  Duration downstream_latency{0};  // L_d: from the latency estimator, or the delay report as a prior
  dsp::ChainParams params{};
};

struct GroupEq {
  dsp::EqSettings eq{};
  bool bypass = false;  // skipped, for comparing with and without
};

struct OutputStatus {
  DeviceId id;
  std::string name;
  OutputState state = OutputState::kOpening;
  double sync_error_ms = 0.0;
  double trim_ppm = 0.0;
  double queued_ms = 0.0;
  std::uint64_t xruns = 0;
  std::uint64_t resyncs = 0;
  std::uint64_t reconnects = 0;
  Duration downstream_latency{0};
  SampleRate device_rate;
  bool dll_locked = false;
  dsp::ChainParams params{};
  dsp::MeterReading meter{};  // after the limiter; what the output is playing
};

struct EngineStatus {
  bool running = false;
  Duration group_latency{0};
  sync::LatencyMode latency_mode = sync::LatencyMode::kBalanced;
  double ring_fill_ms = 0.0;  // timeline written ahead of the nominal ingest position
  double ingest_trim_ppm = 0.0;
  dsp::LoudnessSettings loudness{};
  double loudness_lufs = 0.0;     // the source as the normaliser hears it (meaningful while enabled)
  double loudness_gain_db = 0.0;  // what the normaliser adds; 0 when it is off
  std::string source_name;
  bool source_active = false;
  // The time-line position of the current source's frame 0 (see IngestStatus); with the schedule's
  // sounding_position(now) it says which frame of the source is being heard now. Absent with no source.
  std::optional<double> source_anchor;
  std::size_t outputs = 0;
};

// An output built for the group but not yet in it, so the slow part of adding one (opening its device: a
// Bluetooth link can take hundreds of milliseconds) can run off the control thread. Engine::prepare_output
// builds it on the control thread; open() opens its device on any one thread; Engine::commit_output hands
// it to the engine on the control thread, in one step. Dropped before it is handed over, it closes its
// device. Thread-safety: one thread at a time. Not real-time safe.
class PreparedOutput {
 public:
  PreparedOutput();
  ~PreparedOutput();
  PreparedOutput(PreparedOutput&&) noexcept;
  PreparedOutput& operator=(PreparedOutput&&) noexcept;
  PreparedOutput(const PreparedOutput&) = delete;
  PreparedOutput& operator=(const PreparedOutput&) = delete;

  // Opens the device and builds what depends on its format. Once.
  Status open();
  [[nodiscard]] DeviceId id() const;

  struct State;  // the engine's; opaque here

 private:
  friend class Engine;
  explicit PreparedOutput(std::unique_ptr<State> state);
  std::unique_ptr<State> state_;
};

class Engine {
 public:
  Engine(EngineConfig config, util::Clock& clock);
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Starts the clock origin and, unless deterministic, all threads. Idempotent.
  void start();
  // Stops and joins every thread. Idempotent; also done by the destructor.
  void stop();
  // After stop(): closes every output's device, so whoever owns the hardware can give it back while the
  // outputs themselves stay listed. Idempotent; an output added later opens as usual.
  void close_outputs();
  // Deterministic mode only: one tick of supervisor, ingest, every output and (when due) sync.
  void step();

  void set_source(std::unique_ptr<source::AudioSource> src);
  Status add_output(std::unique_ptr<device::OutputDevice> device, const OutputSettings& settings);
  // add_output in three steps (see PreparedOutput): build on the control thread, open anywhere, hand
  // over on the control thread. commit_output refuses an output that is not open, or one already in.
  Result<PreparedOutput> prepare_output(std::unique_ptr<device::OutputDevice> device,
                                        const OutputSettings& settings);
  Status commit_output(PreparedOutput output);
  Status remove_output(const DeviceId& id);
  // A lost output is reopened now instead of when its backoff runs out: the provider has just reported
  // the device back. Nothing happens to an output that is playing.
  Status retry_output(const DeviceId& id);

  Status set_params(const DeviceId& id, const dsp::ChainParams& params);
  Status set_downstream_latency(const DeviceId& id, Duration latency);
  Status set_latency_mode(sync::LatencyMode mode, std::optional<Duration> custom = std::nullopt);
  Status set_master_gain(float gain);
  // The equaliser every output of the group plays through, after its own.
  Status set_group_eq(const GroupEq& eq);
  [[nodiscard]] GroupEq group_eq() const;
  // The dynamics every output of the group plays through (night mode), after the equalisers.
  Status set_compressor(const dsp::CompressorSettings& c);
  [[nodiscard]] dsp::CompressorSettings compressor() const;
  // Source loudness normalisation, on everything the source plays.
  Status set_loudness(const dsp::LoudnessSettings& l);
  // Clearer dialogue and a mono downmix, on everything the source plays.
  Status set_voice(const dsp::VoiceSettings& v);
  [[nodiscard]] dsp::VoiceSettings voice() const;
  // Applies to outputs added from now on.
  void set_resampler_quality(dsp::ResamplerQuality q);

  // Calibration: mixes `signal` (timeline rate, mono) into one output after its DSP chain, starting at
  // timeline position `position`, so it sounds at schedule().sound_time(position) plus that output's
  // latency error. The engine keeps the signal alive until the output has played it. `channels`: bit 0
  // left, bit 1 right (a hearing check plays one ear at a time).
  Status schedule_probe(const DeviceId& id, std::shared_ptr<const std::vector<float>> signal, double position,
                        float gain, std::uint8_t channels = 3);
  // True once the output has finished the last probe scheduled on it.
  [[nodiscard]] bool probe_finished(const DeviceId& id) const;
  [[nodiscard]] float master_gain() const;
  // The last frames one output played (mono, after the limiter), for a spectrum.
  [[nodiscard]] std::optional<dsp::ScopeBlock> scope(const DeviceId& id) const;

  [[nodiscard]] EngineStatus status() const;
  [[nodiscard]] std::vector<OutputStatus> outputs() const;
  [[nodiscard]] std::optional<OutputStatus> output(const DeviceId& id) const;
  [[nodiscard]] sync::Schedule schedule() const;
  [[nodiscard]] const EngineConfig& config() const noexcept;
  // Number of threads the engine currently owns (for lifecycle tests).
  [[nodiscard]] std::size_t thread_count() const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace huysync::engine
