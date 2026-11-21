// SelfHeal: decides when to check a speaker's timing again while music plays, and whether a check is
// trusted enough to correct it (P23). Opt-in: the microphone listens during playback.
//   - Triggers: a codec change, a reconnect, a burst of underruns, a changed delay report. The check
//     waits `settle` after the trigger, so the speaker has settled before it is measured.
//   - Round robin: every output is checked once every `round_robin`, oldest first.
//   - One check at a time; the same output at most once every `min_between`.
//   - A check is two quiet sweeps under the programme that must both be found and agree; it corrects only
//     when the result is valid, clear of the noise by the gate, and off by at least `min_error_ms`. Each
//     correction is capped at `max_step_ms`: the engine's rate trim then takes it in without a jump, and a
//     larger error is closed over several checks.
// Thread-safety: none (the control thread). Pure: time comes in as arguments.
#pragma once

#include <map>
#include <optional>
#include <span>
#include <string_view>

#include "huysync/api/protocol.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

struct SelfHealConfig {
  Duration round_robin = std::chrono::minutes(20);
  Duration min_between = std::chrono::minutes(2);
  Duration settle = std::chrono::seconds(20);  // a reopened output takes some seconds to lock exactly
  double min_error_ms = 0.5;
  double max_step_ms = 2.0;
  double min_peak_to_floor_db = 20.0;
  double max_spread_ms = 1.0;
};

enum class HealTrigger : std::uint8_t { kCodec, kReconnect, kUnderruns, kDelayReport };
std::string_view to_string(HealTrigger t) noexcept;

struct HealDue {
  DeviceId id;
  std::string reason;  // "round robin" or the trigger
};

class SelfHeal {
 public:
  explicit SelfHeal(SelfHealConfig config = {}) : config_(config) {}

  void trigger(const DeviceId& id, HealTrigger why, TimePoint now);
  void forget(const DeviceId& id);
  // The output to check now, if any (nothing while one is being checked). `members`: the group's outputs.
  std::optional<HealDue> due(TimePoint now, std::span<const DeviceId> members);
  void started(const DeviceId& id, TimePoint now);
  void finished() { checking_ = false; }
  [[nodiscard]] bool checking() const noexcept { return checking_; }

  // From one device's row of a check report: the correction to add to its latency (ms), or why not.
  struct Verdict {
    std::optional<double> correct_ms;
    std::string reason;
  };
  [[nodiscard]] Verdict judge(const Json& row) const;
  [[nodiscard]] const SelfHealConfig& config() const noexcept { return config_; }

 private:
  struct Entry {
    std::optional<TimePoint> seen;                             // joined the group, as far as this knows
    std::optional<TimePoint> checked;                          // last checked
    std::optional<std::pair<TimePoint, HealTrigger>> pending;  // checked at this time, because of this
  };
  SelfHealConfig config_;
  std::map<DeviceId, Entry> entries_;
  bool checking_ = false;
};

}  // namespace huysync::api
