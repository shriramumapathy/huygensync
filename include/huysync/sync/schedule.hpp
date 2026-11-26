// Schedule and latency policy: when each timeline frame must become sound.
//   T(n) = T0 + n / rate + G
// T0 is the timeline origin (the host time at which ingest position 0 is nominally produced) and G is the
// group latency: the largest downstream latency in the group plus a host buffer target plus headroom.
// Thread-safety: value types and pure functions. Real-time safe.
#pragma once

#include <optional>
#include <span>
#include <string_view>

#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::sync {

enum class LatencyMode { kLow, kBalanced, kSafe, kCustom };

std::string_view to_string(LatencyMode m) noexcept;
std::optional<LatencyMode> latency_mode_from_string(std::string_view s) noexcept;

struct LatencyPolicy {
  Duration buffer_target;  // frames each output keeps queued on the host
  Duration headroom;       // margin for radio dropouts and scheduling jitter
  // What a Bluetooth output keeps queued instead. BlueALSA's plugin drains its buffer in bursts from a
  // thread of its own, which can be late under load and then catch up: 40 ms ran dry (an underrun, and
  // the speaker's own jitter buffer re-primes off its calibrated delay). The proof of concept kept its
  // buffers full and never underran; this is that cushion, inside the delay a Bluetooth group has anyway.
  Duration deep_buffer_target;
};

// Ordered: Low < Balanced < Safe in buffer target, headroom and deep buffer target.
LatencyPolicy policy_for(LatencyMode mode) noexcept;

inline constexpr Duration kMaxDownstreamLatency = std::chrono::seconds(2);
inline constexpr Duration kMaxGroupLatency = std::chrono::milliseconds(2500);

// Group latency for a set of downstream latencies. For kCustom, `custom` is the requested G; it is rejected
// (not clamped) if it is below what the slowest device needs with the Low policy or above the maximum.
Result<Duration> group_latency(std::span<const Duration> downstream, LatencyMode mode,
                               std::optional<Duration> custom = std::nullopt);

// What an output of this kind keeps queued under `mode`.
Duration buffer_target_for(LatencyMode mode, bool bluetooth) noexcept;

class Schedule {
 public:
  constexpr Schedule() noexcept = default;
  Schedule(TimePoint origin, Duration group_latency, SampleRate rate = kInternalRate) noexcept
      : origin_(origin), group_latency_(group_latency), rate_(rate) {}

  [[nodiscard]] TimePoint origin() const noexcept { return origin_; }
  [[nodiscard]] Duration group_latency() const noexcept { return group_latency_; }
  [[nodiscard]] SampleRate rate() const noexcept { return rate_; }

  // Scheduled sound time of (fractional) timeline position `pos`.
  [[nodiscard]] TimePoint sound_time(double pos) const noexcept;
  // Timeline position that should be sounding at host time `t`.
  [[nodiscard]] double sounding_position(TimePoint t) const noexcept;
  // Nominal ingest position at host time `t` (the schedule without G).
  [[nodiscard]] double ingest_position(TimePoint t) const noexcept;

 private:
  TimePoint origin_{};
  Duration group_latency_{};
  SampleRate rate_ = kInternalRate;
};

}  // namespace huysync::sync
