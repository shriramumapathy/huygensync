#include <catch2/catch_test_macros.hpp>

#include "support/sim_rig.hpp"

using namespace huysync;
using namespace huysync::test;
using namespace std::chrono_literals;

namespace {
FakeOutputConfig jittery(const std::string& id, double rate, double ppm, int lat_ms, std::uint32_t seed) {
  auto c = fake_config(id, rate, ppm, std::chrono::milliseconds(lat_ms), seed);
  c.wake_jitter = 2ms;
  c.timestamp_jitter = 300us;
  c.pointer_granularity = 8;
  return c;
}
}  // namespace

TEST_CASE("finding_07_dead_device_is_marked_lost", "[sim][regression]") {
  // v12 never cleared `active`: a dead speaker's writer spun on a failing write at real-time priority and
  // the UI never showed it. Here a write error moves it to Lost and its thread stops touching the device.
  SimRig rig;
  rig.add(jittery("a", 48000, 0, 100, 1));
  auto& dead = rig.add(jittery("b", 44100, 50, 150, 2));
  rig.ramp_source();
  rig.start();
  rig.run_for(5s);
  dead.disconnect();
  rig.run_for(100ms);
  REQUIRE(rig.engine().output(DeviceId{"b"})->state == engine::OutputState::kLost);
  const auto calls = dead.wait_calls();
  rig.run_for(10s);
  REQUIRE(rig.engine().output(DeviceId{"b"})->state == engine::OutputState::kLost);
  REQUIRE(dead.wait_calls() == calls);  // parked: no spinning on a dead device
  REQUIRE(rig.engine().output(DeviceId{"a"})->state == engine::OutputState::kLocked);
}

TEST_CASE("finding_22_measured_position_drives_control", "[sim][regression]") {
  // v12 measured snd_pcm_delay and never used it, relying on full buffers and one host clock. Wired
  // outputs with their own crystals drift: +/-200 ppm is 24 ms apart after a minute. Steering by the
  // measured position keeps them together.
  SimRig rig;
  rig.add(jittery("fast", 48000, 200, 30, 1));
  rig.add(jittery("slow", 48000, -200, 30, 2));
  rig.ramp_source();
  rig.start();
  rig.run_for(5s);
  SkewStats stats;
  rig.run_for(60s, [&] {
    if (rig.clock().now().time_since_epoch() % 100ms == 0ms) stats.add(rig.skew_now());
  });
  INFO("worst skew " << stats.worst);
  REQUIRE(stats.samples > 550);
  REQUIRE(stats.worst < 2.0);
  const auto fast = rig.engine().output(DeviceId{"fast"});
  const auto slow = rig.engine().output(DeviceId{"slow"});
  REQUIRE(fast->resyncs == 0);
  REQUIRE(slow->resyncs == 0);
}

TEST_CASE("finding_23_fast_recovery_after_underrun", "[sim][regression]") {
  // v12 refilled after an underrun and then rewound ~170 ms in small hops for seconds, repeating audio.
  // Here one timestamped resync puts the output back in place.
  SimRig rig;
  auto a = jittery("a", 48000, 40, 80, 1);
  auto b = jittery("b", 44100, -70, 160, 2);
  const TimePoint t_under = rig.clock().now() + 10s;
  b.underrun_at.push_back(t_under);
  rig.add(a);
  rig.add(b);
  rig.ramp_source();
  rig.start();
  rig.run_for(9s);
  const auto before = rig.engine().output(DeviceId{"b"})->resyncs;
  rig.run_for(1s);  // underrun happens now
  REQUIRE(rig.fakes()[1]->xruns() == 1);
  SkewStats after;
  rig.run_for(10s, [&] {
    if (rig.clock().now() >= t_under + 1s && rig.clock().now().time_since_epoch() % 50ms == 0ms) {
      after.add(rig.skew_now());
    }
  });
  const auto b_status = rig.engine().output(DeviceId{"b"});
  INFO("resyncs " << b_status->resyncs - before << ", worst skew from 1 s after the underrun "
                  << after.worst);
  REQUIRE(b_status->resyncs - before == 1);
  REQUIRE(after.worst < 2.0);
  REQUIRE(b_status->state == engine::OutputState::kLocked);
}

TEST_CASE("rt_spin_01_graph_delay_larger_than_the_buffer_target", "[sim][regression]") {
  // Found on real hardware (2026-11-13): adding a Bluetooth speaker through PipeWire killed the daemon.
  // Its sink reports a graph delay (codec, transport) larger than the 40 ms buffer target. The engine
  // counted it as fillable queue and wrote nothing, while the backend said "ready" because its own ring
  // was below target, so the output thread spun at real-time priority until the kernel killed the process
  // (RLIMIT_RTTIME, which rtkit requires). The graph delay must count towards sound time and the group
  // latency, never towards the buffer target.
  SimRig rig;
  auto bt_cfg = jittery("bt", 48000, 0, 30, 1);
  bt_cfg.graph_delay = 200ms;
  auto& bt = rig.add(bt_cfg);
  auto& wired = rig.add(jittery("wired", 48000, 0, 30, 2));
  rig.ramp_source();
  rig.start();
  rig.run_for(10s);
  REQUIRE(bt.idle_ready_waits() == 0);
  REQUIRE(wired.idle_ready_waits() == 0);
  REQUIRE(bt.xruns() == 0);
  REQUIRE(rig.engine().output(DeviceId{"bt"})->state == engine::OutputState::kLocked);
  SkewStats stats;
  rig.run_for(10s, [&] {
    if (rig.clock().now().time_since_epoch() % 100ms == 0ms) stats.add(rig.skew_now());
  });
  const auto bs = rig.engine().output(DeviceId{"bt"});
  const auto ws = rig.engine().output(DeviceId{"wired"});
  INFO("worst skew " << stats.worst << " bt err " << bs->sync_error_ms << " q " << bs->queued_ms << " rs "
                     << bs->resyncs << " | wired err " << ws->sync_error_ms << " q " << ws->queued_ms << " G "
                     << to_seconds(rig.engine().status().group_latency) * 1000);
  REQUIRE(stats.samples > 90);
  REQUIRE(stats.worst < 2.0);
}
