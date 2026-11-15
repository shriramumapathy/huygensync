// Internal: the sync thread. Every period it reads each output's timing snapshot, computes its error
// against the schedule, runs that output's controller, publishes a trim or a seek, and moves the output
// between Priming, Locked and Degraded.
// Thread-safety: add() from the control thread (serialised by the engine); tick()/run() on the sync thread.
// Not a real-time thread, but it takes no locks shared with audio threads.
#pragma once

#include <memory>
#include <stop_token>
#include <vector>

#include "huysync/sync/sync_controller.hpp"
#include "huysync/util/clock.hpp"
#include "huysync/util/seqlock.hpp"
#include "huysync/util/spsc_queue.hpp"

#include "output_channel.hpp"

namespace huysync::engine::detail {

class SyncWorker {
 public:
  SyncWorker(const util::SeqLock<ScheduleState>& schedule, util::Clock& clock, sync::ControllerConfig config);

  // Returns false if the hand-over queue is full (the caller retries on the next call).
  bool add(std::shared_ptr<OutputChannel> channel);
  void tick();
  void run(const std::stop_token& stop, Duration period);
  void wake() noexcept { waiter_->notify(); }

  static constexpr Duration kPrimingSettle = std::chrono::milliseconds(300);
  static constexpr Duration kUnmuteWithin = std::chrono::milliseconds(40);
  static constexpr Duration kDegradedAbove = std::chrono::milliseconds(5);
  static constexpr Duration kRecoveredBelow = std::chrono::milliseconds(2);

 private:
  struct Tracked {
    std::shared_ptr<OutputChannel> channel;
    sync::SyncController controller;
    SyncCommand command{};
    std::uint64_t last_xruns = 0;
    bool underrun_pending = false;
    std::uint64_t resyncs = 0;
    bool priming_seen = false;
    TimePoint priming_since{};
    bool step_pending = false;  // the group latency moved; this output has not followed yet
  };
  void process(Tracked& t, TimePoint now, Duration dt, const ScheduleState& sched);

  const util::SeqLock<ScheduleState>& schedule_;
  util::Clock& clock_;
  sync::ControllerConfig config_;
  std::unique_ptr<util::Waiter> waiter_;
  util::SpscQueue<std::shared_ptr<OutputChannel>> incoming_{256};
  std::vector<Tracked> tracked_;
  TimePoint last_{};
  std::int64_t group_latency_ns_ = -1;  // as last seen; -1 before the schedule started
};

}  // namespace huysync::engine::detail
