#include "huysync/sync/schedule.hpp"

#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "huysync/sync/timing_model.hpp"

using namespace huysync;
using namespace huysync::sync;
using namespace std::chrono_literals;

TEST_CASE("latency modes are ordered Low < Balanced < Safe", "[sync]") {
  const std::vector<Duration> l{100ms, 150ms};
  const auto low = group_latency(l, LatencyMode::kLow);
  const auto bal = group_latency(l, LatencyMode::kBalanced);
  const auto safe = group_latency(l, LatencyMode::kSafe);
  REQUIRE((low.ok() && bal.ok() && safe.ok()));
  REQUIRE(*low < *bal);
  REQUIRE(*bal < *safe);
  REQUIRE(*low >= 150ms);
  REQUIRE(policy_for(LatencyMode::kLow).buffer_target < policy_for(LatencyMode::kSafe).buffer_target);
}

TEST_CASE("adding a slower device raises the group latency", "[sync]") {
  std::vector<Duration> l{100ms, 150ms};
  const auto before = group_latency(l, LatencyMode::kBalanced);
  l.push_back(220ms);
  const auto after = group_latency(l, LatencyMode::kBalanced);
  REQUIRE(*after - *before == 70ms);
}

TEST_CASE("custom latency is validated, not clamped", "[sync]") {
  const std::vector<Duration> l{200ms};
  REQUIRE_FALSE(group_latency(l, LatencyMode::kCustom).ok());
  REQUIRE_FALSE(group_latency(l, LatencyMode::kCustom, 210ms).ok());
  REQUIRE(*group_latency(l, LatencyMode::kCustom, 400ms) == 400ms);
  REQUIRE_FALSE(group_latency(l, LatencyMode::kCustom, 3000ms).ok());
  REQUIRE(latency_mode_from_string("safe") == LatencyMode::kSafe);
}

TEST_CASE("schedule maps positions to sound times and back", "[sync]") {
  const TimePoint t0{10s};
  const Schedule s(t0, 250ms);
  REQUIRE(s.sound_time(0.0) == t0 + 250ms);
  REQUIRE(s.sound_time(48000.0) == t0 + 1250ms);
  REQUIRE(s.sounding_position(t0 + 1250ms) == 48000.0);
  REQUIRE(s.ingest_position(t0 + 1s) == 48000.0);
}

TEST_CASE("timing model predicts sound time from the DLL mapping", "[sync]") {
  OutputTiming t;
  t.ref_frame = 1000;
  t.ref_time_ns = (10s).count() * 1;
  t.ref_time_ns = std::chrono::duration_cast<Duration>(10s).count();
  t.seconds_per_frame = 1.0 / 48000.0;
  t.frames_written = 1000 + 4800;  // 100 ms queued
  t.next_position = 0.0;
  const Duration l = 150ms;
  REQUIRE(predicted_sound_time(t, l) == TimePoint{10s + 100ms + 150ms});
  const Schedule s(TimePoint{10s}, 200ms);
  REQUIRE(sync_error(t, l, s) == 50ms);  // 50 ms late
  REQUIRE(frames_for_error(50ms) == 2400.0);
}

TEST_CASE("xrun_04_bluetooth_keeps_a_deeper_buffer_in_every_mode", "[sync]") {
  for (auto m : {LatencyMode::kLow, LatencyMode::kBalanced, LatencyMode::kSafe}) {
    REQUIRE(buffer_target_for(m, true) > buffer_target_for(m, false));
    REQUIRE(buffer_target_for(m, false) == policy_for(m).buffer_target);
  }
  REQUIRE(buffer_target_for(LatencyMode::kBalanced, true) >= std::chrono::milliseconds(120));
  REQUIRE(policy_for(LatencyMode::kLow).deep_buffer_target <
          policy_for(LatencyMode::kSafe).deep_buffer_target);
}
