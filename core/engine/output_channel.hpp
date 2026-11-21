// Internal: the state one output shares with the sync thread and the control side. Holds only lock-free
// structures and atomics; it never holds the device, so the sync thread can keep it alive past removal.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

#include "huysync/dsp/output_chain.hpp"
#include "huysync/engine/engine.hpp"
#include "huysync/sync/timing_model.hpp"
#include "huysync/util/mailbox.hpp"
#include "huysync/util/seqlock.hpp"

namespace huysync::engine::detail {

// Published by control, read by ingest, sync and outputs.
struct ScheduleState {
  bool started = false;
  std::int64_t origin_ns = 0;
  std::int64_t group_latency_ns = 0;
};

inline sync::Schedule to_schedule(const ScheduleState& s) {
  return sync::Schedule{TimePoint{Duration{s.origin_ns}}, Duration{s.group_latency_ns}};
}

// Sync thread -> output thread.
struct SyncCommand {
  double trim = 0.0;
  double seek_frames = 0.0;
  std::uint64_t seek_seq = 0;  // a seek is applied once, when this exceeds the output's ack
  // The timeline position at which to make the jump; negative: at once. Outputs that jump at the same
  // position are heard to jump together, whatever their latencies; jumping at the same moment is not.
  double seek_at = -1.0;
};

// Control -> output: a calibration probe to mix in after the DSP chain, addressed by timeline position so
// it travels exactly the path music does. The samples are owned by the engine until probe_done covers seq.
struct ProbeCommand {
  const float* samples = nullptr;  // at the timeline rate
  std::size_t length = 0;
  double start_position = 0.0;
  float gain = 1.0F;
  std::uint64_t seq = 0;
  std::uint8_t channels = 3;  // bit 0 left, bit 1 right
};

// Sync thread -> status readers.
struct SyncStatus {
  bool valid = false;
  double error_ms = 0.0;
  double trim = 0.0;
  std::uint64_t resyncs = 0;
};

struct OutputChannel {
  OutputChannel(DeviceId device_id, std::string device_name, Duration latency, const dsp::ChainParams& p)
      : id(std::move(device_id)), name(std::move(device_name)), params(p), latency_ns(latency.count()) {}

  const DeviceId id;
  const std::string name;
  util::SeqLock<sync::OutputTiming> timing;
  util::Mailbox<SyncCommand> command;
  util::Mailbox<dsp::ChainParams> params;
  util::SeqLock<SyncStatus> sync_status;
  util::SeqLock<dsp::MeterReading> meter;  // output thread -> status readers
  util::SeqLock<dsp::ScopeBlock> scope;
  util::Mailbox<ProbeCommand> probe;
  std::atomic<OutputState> state{OutputState::kOpening};
  std::atomic<std::int64_t> latency_ns;
  // Delay inside the host the output cannot fill or drain (a sound server's graph), as last observed by
  // the output thread. Part of the output's latency for the group schedule.
  std::atomic<std::int64_t> fixed_delay_ns{0};
  std::atomic<std::uint32_t> device_rate{0};
  std::atomic<std::uint64_t> reconnects{0};
  std::atomic<bool> retired{false};

  // Moves state from `from` to `to` only if it is still `from` (never overwrites Lost from sync).
  bool transition(OutputState from, OutputState to) noexcept {
    return state.compare_exchange_strong(from, to, std::memory_order_acq_rel);
  }
};

}  // namespace huysync::engine::detail
