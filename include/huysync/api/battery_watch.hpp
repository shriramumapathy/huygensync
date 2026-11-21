// BatteryWatch: what each speaker's battery readings mean for the group. From the readings it keeps how
// fast a speaker is discharging, so it can say how long is left, and it reports when a speaker crosses a
// threshold: warn (20 %), low (10 %), leave (5 %: it should fade out of the group before it cuts out), and
// charged (back at 30 % after leaving). Levels have hysteresis: a reading that wobbles around a threshold
// is reported once.
// Bluetooth speakers report their charge coarsely (often in steps of 10 %), so the rate is taken over the
// whole current discharge, from its first reading to its last, and only once it spans five minutes and
// two different values. A rise means charging: the discharge starts again.
// Thread-safety: none; the control thread owns it. Not real-time safe.
#pragma once

#include <map>
#include <optional>
#include <string_view>

#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

struct BatteryThresholds {
  int warn = 20;
  int low = 10;
  int leave = 5;  // 0: never leave the group
  int rejoin = 30;
  bool operator==(const BatteryThresholds&) const = default;
};
// 0 <= leave < low < warn <= 100 and leave < rejoin <= 100.
Status validate(const BatteryThresholds& t);

enum class BatteryLevel : std::uint8_t { kOk, kWarn, kLow, kLeave };
std::string_view to_string(BatteryLevel l) noexcept;

// What a reading changed.
enum class BatteryChange : std::uint8_t { kNone, kWarn, kLow, kLeave, kCharged };
std::string_view to_string(BatteryChange c) noexcept;

class BatteryWatch {
 public:
  static constexpr Duration kMinSpan = std::chrono::minutes(5);
  static constexpr int kHysteresis = 3;  // percent above a threshold before its level is left

  BatteryWatch() = default;
  explicit BatteryWatch(BatteryThresholds t) : t_(t) {}
  void set_thresholds(BatteryThresholds t) { t_ = t; }
  [[nodiscard]] const BatteryThresholds& thresholds() const noexcept { return t_; }

  // One reading, 0..100. Returns what it changed.
  BatteryChange update(const DeviceId& id, int percent, TimePoint now);
  [[nodiscard]] BatteryLevel level(const DeviceId& id) const;
  // How long until empty at the current rate; nullopt while charging or not known yet.
  [[nodiscard]] std::optional<Duration> time_left(const DeviceId& id) const;
  void forget(const DeviceId& id) { devices_.erase(id); }

 private:
  struct State {
    int percent = 100;
    TimePoint run_start{};
    int run_start_percent = 100;
    TimePoint last_change{};
    BatteryLevel level = BatteryLevel::kOk;
    bool left = false;  // reached leave: "charged" comes at rejoin
  };
  BatteryThresholds t_{};
  std::map<DeviceId, State> devices_;
};

}  // namespace huysync::api
