// Internal: one output's audio loop. wait for the device -> read its timing -> update the DLL -> pick up
// parameters and sync commands -> render exactly enough frames to refill the buffer target -> write ->
// publish timing. On a write error or no progress for lost_timeout it parks in Lost and does nothing until
// the supervisor has reopened the device.
// Thread-safety: step()/run() on the output thread only. open() only while parked or before the thread
// starts. resume()/wake() from any thread. Real-time safe: step().
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <stop_token>
#include <vector>

#include "huysync/device/output_device.hpp"
#include "huysync/dsp/output_chain.hpp"
#include "huysync/sync/delay_locked_loop.hpp"
#include "huysync/timeline/timeline_ring.hpp"
#include "huysync/util/clock.hpp"

#include "output_channel.hpp"
#include "timeline_fetcher.hpp"

namespace huysync::engine::detail {

struct WorkerConfig {
  Duration period{};
  Duration buffer_target{};
  Duration lost_timeout{};
  Duration crossfade{};
  Duration fade_in{};  // an output that starts to play rises to its level over this long; 0: at once
  dsp::ResamplerQuality quality = dsp::ResamplerQuality::kBalanced;
  sync::DllConfig dll{};
  Frames ring_capacity{};
};

class OutputWorker {
 public:
  OutputWorker(device::OutputDevice& device, std::shared_ptr<OutputChannel> channel,
               const timeline::TimelineRing& ring, const util::SeqLock<ScheduleState>& schedule,
               util::Clock& clock, const WorkerConfig& config);

  // Opens (or reopens) the device and (re)builds everything that depends on its format. Not RT.
  Status open();
  // One iteration. Returns false when parked in Lost. HUYSYNC_RT
  bool step(Duration wait_timeout);
  // Thread body: steps until stopped; while parked, sleeps on its waiter.
  void run(const std::stop_token& stop);

  [[nodiscard]] bool parked() const noexcept { return phase_.load(std::memory_order_acquire) == kParked; }
  // Called by the supervisor after a successful open() of a parked worker.
  void resume();
  // Wakes the thread (stop requests).
  void wake() noexcept;

 private:
  enum Phase : int { kRunning, kParked, kResumed };
  void go_lost() noexcept;
  [[nodiscard]] std::int64_t frames_wanted(const device::TimingSnapshot& snap) const noexcept;
  void reset_position(double timeline_pos) noexcept;
  void apply_seek(double frames) noexcept;
  [[nodiscard]] double next_timeline_position() noexcept;
  void publish(const device::TimingSnapshot& snap, std::int64_t written, std::int64_t queued) noexcept;
  void smooth_fixed_delay(device::TimingSnapshot& snap) noexcept;
  // Adds the active probe to `block`, whose first frame carries timeline position p0. HUYSYNC_RT
  void mix_probe(std::span<float> block, double p0, double ratio) noexcept;

  device::OutputDevice& device_;
  std::shared_ptr<OutputChannel> channel_;
  const util::SeqLock<ScheduleState>& schedule_;
  util::Clock& clock_;
  WorkerConfig config_;
  std::unique_ptr<util::Waiter> waiter_;

  device::StreamFormat format_{};
  std::unique_ptr<dsp::OutputChain> chain_;
  std::unique_ptr<sync::DelayLockedLoop> dll_;
  TimelineFetcher fetcher_;
  std::vector<float> out_;
  std::int64_t target_frames_ = 0;

  std::atomic<int> phase_{kRunning};
  bool needs_position_ = true;
  bool playing_ = false;
  std::uint64_t xruns_ = 0;
  static constexpr double kFixedSmoothing = 0.01;  // per wake: about a second at a 10 ms period
  static constexpr Duration kFixedStep = std::chrono::milliseconds(20);
  double fixed_avg_ = -1.0;  // frames; < 0: no sample since open
  std::uint64_t seek_ack_ = 0;
  dsp::ScopeBlock scope_{};  // filled and published by the output thread; too large for its stack
  ProbeCommand probe_{};
  std::uint64_t probe_done_ = 0;
  std::int64_t base_ = 0;  // timeline position of chain input index 0
  bool seek_pending_ = false;
  std::int64_t seek_index_ = 0;
  std::int64_t seek_delta_ = 0;
  TimePoint last_progress_{};
};

}  // namespace huysync::engine::detail
