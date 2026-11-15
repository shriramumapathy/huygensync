#include "sync_worker.hpp"

#include <algorithm>
#include <cmath>

#include "huysync/sync/timing_model.hpp"

namespace huysync::engine::detail {

SyncWorker::SyncWorker(const util::SeqLock<ScheduleState>& schedule, util::Clock& clock,
                       sync::ControllerConfig config)
    : schedule_(schedule), clock_(clock), config_(config), waiter_(clock.make_waiter()) {}

bool SyncWorker::add(std::shared_ptr<OutputChannel> channel) {
  return incoming_.try_push(std::move(channel));
}

void SyncWorker::tick() {
  while (auto ch = incoming_.try_pop()) {
    Tracked t{std::move(*ch), sync::SyncController{config_}};
    tracked_.push_back(std::move(t));
  }
  // Dropping a retired channel here is the last reference the sync thread holds.
  std::erase_if(tracked_,
                [](const Tracked& t) { return t.channel->retired.load(std::memory_order_acquire); });
  const TimePoint now = clock_.now();
  const Duration dt = last_ == TimePoint{} ? Duration{0} : now - last_;
  last_ = now;
  const ScheduleState sched = schedule_.load();
  if (!sched.started) return;
  // The group latency moved (an output with a longer delay joined, or the slowest one left): every
  // output is off by the same step. Left to the controllers, one just past the resync threshold jumps
  // while one just short of it slews for seconds, and the group falls apart; so they all jump at once.
  if (group_latency_ns_ >= 0 && sched.group_latency_ns != group_latency_ns_) {
    for (auto& t : tracked_) t.step_pending = true;
  }
  group_latency_ns_ = sched.group_latency_ns;
  for (auto& t : tracked_) process(t, now, dt, sched);
}

void SyncWorker::process(Tracked& t, TimePoint now, Duration dt, const ScheduleState& sched) {
  OutputChannel& ch = *t.channel;
  const sync::OutputTiming timing = ch.timing.load();
  const OutputState state = ch.state.load(std::memory_order_acquire);
  SyncStatus status;
  if (!timing.valid || state == OutputState::kLost || state == OutputState::kOpening) {
    t.controller.reset();
    t.priming_seen = false;
    t.command.trim = 0.0;
    t.last_xruns = timing.valid ? timing.xruns : 0;
    t.underrun_pending = false;
    t.step_pending = false;  // it starts from the schedule when it opens
    status.resyncs = t.resyncs;
    ch.sync_status.store(status);
    return;
  }
  if (timing.xruns != t.last_xruns) {
    t.last_xruns = timing.xruns;
    t.underrun_pending = true;
  }
  const Duration latency{ch.latency_ns.load(std::memory_order_relaxed)};
  const Duration err = sync::sync_error(timing, latency, to_schedule(sched));
  const Duration mag = err < Duration{0} ? -err : err;
  const bool awaiting_seek = timing.seek_ack < t.command.seek_seq;

  if (!awaiting_seek) {
    std::optional<double> seek;
    double seek_at = -1.0;
    if (t.step_pending && mag > config_.catchup_threshold) {
      t.controller.reset();
      t.command.trim = 0.0;
      seek = sync::frames_for_error(err);
      // Where ingest is now: no output has written that far (each is behind it by the group latency
      // less its own), so every output can still make the jump exactly there.
      seek_at = to_schedule(sched).ingest_position(now);
    } else if (timing.locked) {
      const auto d = t.controller.update(err, dt, t.underrun_pending);
      t.command.trim = d.trim;
      seek = d.seek_frames;
    } else {
      // Before the DLL has locked its rate, only gross errors are acted on; no trimming on a guess.
      t.command.trim = 0.0;
      if (t.underrun_pending || mag > config_.resync_threshold) seek = sync::frames_for_error(err);
    }
    if (seek) {
      t.command.seek_frames = *seek;
      t.command.seek_at = seek_at;
      ++t.command.seek_seq;
      ++t.resyncs;
    }
    t.underrun_pending = false;
    t.step_pending = false;
  }
  ch.command.publish(t.command);

  // State machine for playing outputs.
  if (state == OutputState::kPriming) {
    if (!t.priming_seen) {
      t.priming_seen = true;
      t.priming_since = now;
    }
    if (!awaiting_seek && mag < kUnmuteWithin && now - t.priming_since >= kPrimingSettle) {
      ch.transition(OutputState::kPriming, OutputState::kLocked);
    }
  } else if (state == OutputState::kLocked && mag > kDegradedAbove && !awaiting_seek) {
    ch.transition(OutputState::kLocked, OutputState::kDegraded);
  } else if (state == OutputState::kDegraded && mag < kRecoveredBelow) {
    ch.transition(OutputState::kDegraded, OutputState::kLocked);
  }

  status.valid = true;
  status.error_ms = to_ms(err);
  status.trim = t.command.trim;
  status.resyncs = t.resyncs;
  ch.sync_status.store(status);
}

void SyncWorker::run(const std::stop_token& stop, Duration period) {
  const std::stop_callback on_stop(stop, [this] { wake(); });
  TimePoint next = clock_.now();
  while (!stop.stop_requested()) {
    tick();
    next += period;
    const TimePoint now = clock_.now();
    if (next < now) next = now;  // never try to catch up a backlog of ticks
    waiter_->wait_until(next);
  }
}

}  // namespace huysync::engine::detail
