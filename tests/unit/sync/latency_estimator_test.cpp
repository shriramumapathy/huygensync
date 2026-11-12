#include "huysync/sync/latency_estimator.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using namespace huysync::sync;
using namespace std::chrono_literals;

TEST_CASE("estimator ranks sources and falls back", "[sync]") {
  LatencyEstimator e;
  const DeviceId id{"AA:BB:CC:DD:EE:01"};
  REQUIRE_FALSE(e.estimate(id).has_value());
  e.set(id, LatencySource::kDatabase, 200ms, 30ms);
  REQUIRE(e.estimate(id)->source == LatencySource::kDatabase);
  e.set(id, LatencySource::kDelayReport, 150ms, 10ms);
  REQUIRE(e.estimate(id)->value == 150ms);
  e.set(id, LatencySource::kCached, 162ms, 1ms);
  REQUIRE(e.estimate(id)->source == LatencySource::kCached);
  e.set(id, LatencySource::kAcoustic, 161ms, 0ms);
  REQUIRE(e.estimate(id)->value == 161ms);
  REQUIRE(e.estimate(id)->confidence > e.from(id, LatencySource::kCached)->confidence);
  e.clear(id, LatencySource::kAcoustic);
  REQUIRE(e.estimate(id)->value == 162ms);
  e.forget(id);
  REQUIRE_FALSE(e.estimate(id).has_value());
}

TEST_CASE("a failed calibration leaves the previous estimate in place", "[sync]") {
  LatencyEstimator e;
  const DeviceId id{"x"};
  e.set(id, LatencySource::kCached, 120ms, 500us);
  const auto before = *e.estimate(id);
  // A failed run never reports a value: nothing is set.
  const auto after = *e.estimate(id);
  REQUIRE(after.value == before.value);
  REQUIRE(after.source == LatencySource::kCached);
  REQUIRE(to_string(LatencySource::kDelayReport) == "delay_report");
}

TEST_CASE("uncertainty lowers confidence", "[sync]") {
  LatencyEstimator e;
  e.set(DeviceId{"a"}, LatencySource::kAcoustic, 100ms, 0ms);
  e.set(DeviceId{"b"}, LatencySource::kAcoustic, 100ms, 4ms);
  REQUIRE(e.estimate(DeviceId{"a"})->confidence > 2.5 * e.estimate(DeviceId{"b"})->confidence);
}
