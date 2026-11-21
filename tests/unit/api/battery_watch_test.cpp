#include "huysync/api/battery_watch.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using namespace huysync::api;
using namespace std::chrono_literals;

namespace {
const DeviceId kSpk{"spk"};
const TimePoint t0{std::chrono::seconds(10'000)};
}  // namespace

TEST_CASE("battery levels are reported once on the way down, with hysteresis", "[api][battery]") {
  BatteryWatch w;
  REQUIRE(w.update(kSpk, 60, t0) == BatteryChange::kNone);
  REQUIRE(w.update(kSpk, 20, t0 + 1min) == BatteryChange::kWarn);
  REQUIRE(w.update(kSpk, 21, t0 + 2min) == BatteryChange::kNone);  // wobbling at the threshold
  REQUIRE(w.update(kSpk, 20, t0 + 3min) == BatteryChange::kNone);
  REQUIRE(w.level(kSpk) == BatteryLevel::kWarn);
  REQUIRE(w.update(kSpk, 10, t0 + 4min) == BatteryChange::kLow);
  REQUIRE(w.update(kSpk, 5, t0 + 5min) == BatteryChange::kLeave);
  REQUIRE(w.update(kSpk, 4, t0 + 6min) == BatteryChange::kNone);
  // Charging: nothing until it is back at the rejoin level, then once.
  REQUIRE(w.update(kSpk, 15, t0 + 20min) == BatteryChange::kNone);
  REQUIRE(w.update(kSpk, 30, t0 + 40min) == BatteryChange::kCharged);
  REQUIRE(w.update(kSpk, 40, t0 + 50min) == BatteryChange::kNone);
  REQUIRE(w.level(kSpk) == BatteryLevel::kOk);
  REQUIRE(w.update(kSpk, 140, t0 + 51min) == BatteryChange::kNone);  // not a reading
}

TEST_CASE("time left comes from the whole discharge, once it is long enough", "[api][battery]") {
  BatteryWatch w;
  w.update(kSpk, 100, t0);
  REQUIRE_FALSE(w.time_left(kSpk).has_value());
  w.update(kSpk, 100, t0 + 10min);
  REQUIRE_FALSE(w.time_left(kSpk).has_value());  // nothing used yet
  w.update(kSpk, 90, t0 + 30min);
  // 10 % in 30 minutes: 90 % lasts 270 minutes.
  REQUIRE(*w.time_left(kSpk) == std::chrono::duration_cast<Duration>(270min));
  w.update(kSpk, 95, t0 + 40min);  // on the charger: the rate starts again
  REQUIRE_FALSE(w.time_left(kSpk).has_value());
  w.update(kSpk, 94, t0 + 41min);
  REQUIRE_FALSE(w.time_left(kSpk).has_value());  // under five minutes of discharge
}

TEST_CASE("battery thresholds must be in order", "[api][battery]") {
  REQUIRE(validate(BatteryThresholds{}).ok());
  REQUIRE(validate(BatteryThresholds{20, 10, 0, 30}).ok());  // never leave
  REQUIRE_FALSE(validate(BatteryThresholds{10, 20, 5, 30}).ok());
  REQUIRE_FALSE(validate(BatteryThresholds{20, 10, 5, 5}).ok());
  REQUIRE_FALSE(validate(BatteryThresholds{120, 10, 5, 30}).ok());
  BatteryWatch never(BatteryThresholds{20, 10, 0, 30});
  never.update(kSpk, 1, t0);
  REQUIRE(never.level(kSpk) == BatteryLevel::kLow);
}
