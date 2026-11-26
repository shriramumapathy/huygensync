// FakeOutput: a simulated output device for tests and demos.
// It consumes frames at native_rate * (1 + ppm) of *true* (clock) time, reports its hardware pointer in
// steps of `pointer_granularity` frames with optional timestamp jitter, wakes late by up to `wake_jitter`,
// and can be scripted to stall, disconnect, reconnect and underrun. It keeps a log of what it played and
// when it became sound (consumption time + downstream_latency), so tests measure real skew independently
// of the engine's own estimates.
// Thread-safety: the OutputDevice methods follow the interface rules. disconnect()/set_stalled() may be
// called from any thread. The played-audio queries (sounding()) are for deterministic tests, or for any
// thread when shared_log is set.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <vector>

#include "huysync/device/output_device.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::fake {

// Outlives the FakeOutput so a test can check what happened to a device the engine has destroyed.
struct FakeOutputProbe {
  std::atomic<bool> closed{false};
  std::atomic<bool> destroyed{false};
  std::atomic<int> calls_after_close{0};  // wait/timing/write while closed: must stay 0
  std::atomic<std::uint64_t> wait_calls{0};
  // kReady returned and the next call was another wait, with no write in between: the output thread
  // would spin on a real device. Must stay 0.
  std::atomic<std::uint64_t> idle_ready_waits{0};
};

struct FakeOutputConfig {
  device::DeviceInfo info;
  double native_rate = 48000.0;
  double ppm = 0.0;
  Duration downstream_latency{0};
  // Like a sound server's graph: reported in frames_queued and frames_fixed, cannot be filled, and really
  // delays the sound.
  Duration graph_delay{0};
  // Noise in the reported graph delay only (uniform, +/- this much per timing() call); the sound is not
  // moved. A Bluetooth PCM reports its codec and transport delay this coarsely.
  Duration graph_delay_jitter{0};
  Duration wake_jitter{0};
  Duration timestamp_jitter{0};
  std::int64_t pointer_granularity = 1;
  Frames buffer_size{0};  // 0: four times the requested buffer target
  std::uint32_t seed = 1;
  std::optional<TimePoint> stall_at;
  std::optional<TimePoint> disconnect_at;
  std::optional<TimePoint> reconnect_at;  // after a disconnect, open() fails until this time
  std::vector<TimePoint> underrun_at;     // the device drops its queue at these times
  // A transfer thread that falls behind (BlueALSA's plugin moves our buffer on from a thread of its own):
  // from each start for its length, the writer sees no progress and is not woken, while the device goes
  // on playing what is queued; then the pointer catches up at once. An underrun if the queue runs out.
  std::vector<std::pair<TimePoint, Duration>> pointer_freezes;
  bool fail_open = false;
  std::shared_ptr<FakeOutputProbe> probe;
  // Guard the sound log with a mutex so sounding() may be called from another thread while the device
  // plays (the daemon's fake room). Off by default: a lock on the write path would make the fake
  // unusable for the real-time checks.
  bool shared_log = false;
};

class FakeOutput final : public device::OutputDevice {
 public:
  FakeOutput(FakeOutputConfig config, util::Clock& clock);
  ~FakeOutput() override;
  FakeOutput(const FakeOutput&) = delete;
  FakeOutput& operator=(const FakeOutput&) = delete;

  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return config_.info; }
  Result<device::StreamFormat> open(const device::StreamRequest& request) override;
  device::WaitResult wait_writable(Duration timeout) override;
  [[nodiscard]] device::TimingSnapshot timing() override;
  Result<std::size_t> write(std::span<const float> frames) override;
  void close() override;
  void interrupt() noexcept override;

  // --- test controls --------------------------------------------------------------------------
  void disconnect() noexcept { disconnected_.store(true, std::memory_order_release); }
  void set_stalled(bool s) noexcept { stalled_.store(s, std::memory_order_release); }
  // Deterministic tests only: the delay after the buffer changes (a Bluetooth stream restarting).
  void set_graph_delay(Duration d) noexcept { config_.graph_delay = d; }
  // Deterministic tests only: after a disconnect, open() succeeds from `t` on.
  void set_reconnect_at(TimePoint t) { config_.reconnect_at = t; }
  [[nodiscard]] std::uint64_t wait_calls() const noexcept { return probe_->wait_calls.load(); }
  [[nodiscard]] std::uint64_t idle_ready_waits() const noexcept { return probe_->idle_ready_waits.load(); }
  [[nodiscard]] std::uint64_t xruns() const noexcept { return xruns_.load(std::memory_order_relaxed); }
  [[nodiscard]] int opens() const noexcept { return opens_.load(std::memory_order_relaxed); }
  [[nodiscard]] bool is_open() const noexcept { return open_.load(std::memory_order_relaxed); }
  [[nodiscard]] std::int64_t frames_played() const noexcept { return lifetime_consumed_; }
  [[nodiscard]] Duration true_latency() const noexcept { return config_.downstream_latency; }
  [[nodiscard]] double true_rate() const noexcept { return rate_; }
  // Stereo sample that is sounding at true time `t`, or nullopt if the device was silent then.
  [[nodiscard]] std::optional<std::array<float, 2>> sounding(TimePoint t) const;
  // The same, as a microphone hears it: the band-limited signal between the samples (windowed sinc), not a
  // straight line between them, which would dull the top octave. sounding() stays linear because the skew
  // tests decode positions from a ramp, which a sinc would ring on.
  [[nodiscard]] std::optional<std::array<float, 2>> heard(TimePoint t) const;
  // True time up to which sounding() and heard() are final; TimePoint::max() while the device is closed or
  // disconnected (it plays nothing more until reopened, later). The log only grows when the output thread
  // calls the device, so a reader on another thread (the daemon's fake room) that reads past this would
  // record a late output thread as silence.
  [[nodiscard]] TimePoint settled_until() const;
  // Raw played samples (left channel) starting at true time `from`, one per device frame; for analysis.
  [[nodiscard]] std::vector<float> played_since(TimePoint from, std::size_t max_frames) const;

 private:
  struct Segment {
    double start_s;            // true time the first frame of this run was consumed
    std::int64_t first_frame;  // lifetime frame index
    std::int64_t end_frame;    // exclusive; open segments use INT64_MAX
  };
  void advance(TimePoint now) noexcept;
  void stop_running(double at_s, std::int64_t consumed_lifetime) noexcept;
  [[nodiscard]] double ready_time_s() const noexcept;
  [[nodiscard]] double seconds(TimePoint t) const noexcept { return to_seconds(t); }

  void note_call() noexcept;

  FakeOutputConfig config_;
  mutable std::mutex log_mutex_;
  std::shared_ptr<FakeOutputProbe> probe_;
  util::Clock& clock_;
  double rate_;
  std::unique_ptr<util::Waiter> waiter_;
  std::mt19937 rng_;
  std::uniform_real_distribution<double> unit_{0.0, 1.0};

  std::atomic<bool> disconnected_{false};
  std::atomic<bool> stalled_{false};
  std::atomic<bool> interrupted_{false};
  std::atomic<bool> open_{false};
  std::atomic<int> opens_{0};
  std::atomic<std::uint64_t> xruns_{0};

  // Owned by the output thread.
  device::StreamFormat format_{};
  std::int64_t wake_threshold_ = 0;  // ready when queued <= this
  std::int64_t written_ = 0;         // since open
  std::int64_t consumed_ = 0;        // since open
  bool running_ = false;
  bool last_wait_ready_ = false;  // for idle_ready_waits
  double run_start_s_ = 0.0;
  std::int64_t run_start_consumed_ = 0;
  double stalled_since_s_ = -1.0;
  std::size_t next_underrun_ = 0;
  std::int64_t frozen_reported_ = -1;  // the pointer the writer sees during a freeze
  // The end of the pointer freeze `now` falls in, if any.
  [[nodiscard]] std::optional<TimePoint> freeze_end(TimePoint now) const noexcept;
  double pending_jitter_s_ = -1.0;
  std::int64_t lifetime_base_ = 0;  // lifetime index of frame 0 of this open
  std::int64_t lifetime_consumed_ = 0;
  TimePoint advanced_at_{};     // the last advance(), under log_mutex_ with shared_log
  std::vector<float> history_;  // lifetime frames, ring of kHistory frames, stereo
  std::vector<Segment> segments_;
  static constexpr std::int64_t kHistory = std::int64_t{1} << 20;
};

}  // namespace huysync::backends::fake
