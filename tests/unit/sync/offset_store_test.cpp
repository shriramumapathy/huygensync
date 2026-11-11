#include "huysync/sync/offset_store.hpp"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace huysync;
using namespace huysync::sync;
using namespace std::chrono_literals;

namespace {
const DeviceId kA{"AA:AA"};
const DeviceId kB{"BB:BB"};
const DeviceId kC{"CC:CC"};

Duration offset_of(const GroupTargets& g, const DeviceId& id) {
  for (const auto& d : g.devices) {
    if (d.id == id) return d.normalised_offset;
  }
  return Duration{-1};
}
}  // namespace

TEST_CASE("normalisation makes the fastest device zero", "[sync]") {
  OffsetStore s;
  REQUIRE(s.set_latency(kA, 100ms).ok());
  REQUIRE(s.set_latency(kB, 150ms).ok());
  REQUIRE(s.set_latency(kC, 180ms).ok());
  const std::vector<DeviceId> g{kA, kB, kC};
  const auto t = s.targets(g, LatencyMode::kBalanced);
  REQUIRE(t.ok());
  REQUIRE(offset_of(*t, kA) == 0ms);
  REQUIRE(offset_of(*t, kB) == 50ms);
  REQUIRE(offset_of(*t, kC) == 80ms);
  REQUIRE(t->group_latency == 180ms + policy_for(LatencyMode::kBalanced).buffer_target +
                                  policy_for(LatencyMode::kBalanced).headroom);
}

TEST_CASE("removing the fastest device renormalises", "[sync]") {
  OffsetStore s;
  REQUIRE(s.set_latency(kA, 100ms).ok());
  REQUIRE(s.set_latency(kB, 150ms).ok());
  REQUIRE(s.set_latency(kC, 180ms).ok());
  const std::vector<DeviceId> g{kB, kC};
  const auto t = s.targets(g, LatencyMode::kLow);
  REQUIRE(offset_of(*t, kB) == 0ms);
  REQUIRE(offset_of(*t, kC) == 30ms);
}

TEST_CASE("trims shift the effective latency", "[sync]") {
  OffsetStore s;
  REQUIRE(s.set_latency(kA, 100ms).ok());
  REQUIRE(s.set_latency(kB, 100ms).ok());
  REQUIRE(s.set_trim(kB, -5ms).ok());
  const std::vector<DeviceId> g{kA, kB};
  const auto t = s.targets(g, LatencyMode::kLow);
  REQUIRE(offset_of(*t, kA) == 5ms);
  REQUIRE(offset_of(*t, kB) == 0ms);
}

TEST_CASE("finding_03_offset_is_bounded", "[sync][regression]") {
  // v12 accepted any OFFSET and wrote past a 2 s delay line. Here out-of-range values are rejected and the
  // stored value is unchanged.
  OffsetStore s;
  REQUIRE(s.set_latency(kA, 100ms).ok());
  REQUIRE(s.set_latency(kA, 3000ms).error().code == ErrorCode::kOutOfRange);
  REQUIRE(s.set_latency(kA, -1ms).error().code == ErrorCode::kOutOfRange);
  REQUIRE(*s.latency(kA) == 100ms);
  REQUIRE(s.set_trim(kA, 600ms).error().code == ErrorCode::kOutOfRange);
  REQUIRE(s.trim(kA) == 0ms);
  // Even the sum of a maximal latency and trim is capped at the maximum the schedule supports.
  REQUIRE(s.set_latency(kA, kMaxDownstreamLatency).ok());
  REQUIRE(s.set_trim(kA, kMaxTrim).ok());
  const std::vector<DeviceId> g{kA};
  const auto t = s.targets(g, LatencyMode::kSafe);
  REQUIRE(t.ok());
  REQUIRE(t->devices[0].effective_latency == kMaxDownstreamLatency);
  REQUIRE(t->group_latency <= kMaxDownstreamLatency + 200ms);
}

TEST_CASE("finding_24_single_normalisation_path", "[sync][regression]") {
  // v12 normalised in four places and calibration reset the session baseline, so cached offsets of absent
  // speakers drifted. Stored values here are absolute and survive any group change untouched.
  OffsetStore s;
  REQUIRE(s.set_latency(kA, 120ms).ok());
  REQUIRE(s.set_latency(kB, 170ms).ok());
  REQUIRE(s.set_latency(kC, 90ms).ok());
  const std::vector<DeviceId> ab{kA, kB};
  const auto t1 = s.targets(ab, LatencyMode::kBalanced);
  // "Calibrate" only C while A and B are absent.
  REQUIRE(s.set_latency(kC, 95ms).ok());
  const auto t2 = s.targets(ab, LatencyMode::kBalanced);
  REQUIRE(*s.latency(kA) == 120ms);
  REQUIRE(*s.latency(kB) == 170ms);
  REQUIRE(t1->group_latency == t2->group_latency);
  REQUIRE(offset_of(*t1, kB) == offset_of(*t2, kB));
  // Bringing everyone together normalises once, relative to the fastest present device.
  const std::vector<DeviceId> abc{kA, kB, kC};
  const auto t3 = s.targets(abc, LatencyMode::kBalanced);
  REQUIRE(offset_of(*t3, kC) == 0ms);
  REQUIRE(offset_of(*t3, kA) == 25ms);
  REQUIRE(offset_of(*t3, kB) == 75ms);
}

TEST_CASE("unknown latencies fall back to the given default", "[sync]") {
  OffsetStore s;
  const std::vector<DeviceId> g{kA};
  const auto t = s.targets(g, LatencyMode::kLow, std::nullopt, 150ms);
  REQUIRE_FALSE(t->devices[0].latency_known);
  REQUIRE(t->devices[0].effective_latency == 150ms);
}
