#include "huysync/api/health.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using namespace huysync::api;
using namespace std::chrono_literals;

TEST_CASE("health is good with nothing audible, fair after a glitch, poor when away or failing", "[api]") {
  REQUIRE(rate_health({}) == Health::kGood);
  REQUIRE(rate_health({1, 0, 0, false}) == Health::kFair);
  REQUIRE(rate_health({0, 1, 0, false}) == Health::kFair);
  REQUIRE(rate_health({0, 0, 1, false}) == Health::kFair);
  REQUIRE(rate_health({3, 2, 0, false}) == Health::kFair);
  REQUIRE(rate_health({4, 2, 0, false}) == Health::kPoor);
  REQUIRE(rate_health({0, 0, 2, false}) == Health::kPoor);
  REQUIRE(rate_health({0, 0, 0, true}) == Health::kPoor);
  REQUIRE(to_string(Health::kFair) == "fair");
}

TEST_CASE("health counts what happened within the last minute only", "[api]") {
  HealthTracker h;
  const DeviceId id{"spk"};
  TimePoint t{};
  for (int s = 0; s <= 10; ++s) h.update(id, t + std::chrono::seconds(s), 5, 0, 0, false);
  REQUIRE(h.window(id).xruns == 0);  // counters that were already there are not news
  h.update(id, t + 11s, 7, 1, 0, false);
  REQUIRE(h.window(id).xruns == 2);
  REQUIRE(h.window(id).resyncs == 1);
  // A minute later, with nothing new, it has aged out.
  for (int s = 12; s <= 75; ++s) h.update(id, t + std::chrono::seconds(s), 7, 1, 0, false);
  REQUIRE(h.window(id).xruns == 0);
  REQUIRE(rate_health(h.window(id)) == Health::kGood);
  // Updates more often than once a second keep one sample per second, with the newest counters.
  for (int ms = 0; ms < 1000; ms += 10) h.update(id, t + 76s + std::chrono::milliseconds(ms), 8, 1, 0, false);
  REQUIRE(h.window(id).xruns == 1);
  // Away now.
  h.update(id, t + 77s, 8, 1, 1, true);
  REQUIRE(h.window(id).away);
  REQUIRE(rate_health(h.window(id)) == Health::kPoor);
}

TEST_CASE("an output added again starts a fresh health history", "[api]") {
  HealthTracker h;
  const DeviceId id{"spk"};
  h.update(id, TimePoint{} + 1s, 0, 0, 0, false);
  h.update(id, TimePoint{} + 2s, 9, 0, 3, false);
  REQUIRE(rate_health(h.window(id)) == Health::kPoor);
  h.update(id, TimePoint{} + 3s, 0, 0, 0, false);  // counters went back to zero: a new output
  REQUIRE(h.window(id).xruns == 0);
  h.forget(id);
  REQUIRE(h.window(id).xruns == 0);
  REQUIRE(h.window(DeviceId{"other"}).reconnects == 0);
}
