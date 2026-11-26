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

TEST_CASE("hw_run_01_noisy_bluetooth_delay_does_not_move_the_group", "[sim][regression]") {
  // Found on real speakers (2026-11-14): a BlueALSA PCM reports its codec and transport delay with several
  // milliseconds of noise. The engine adopted every change over 5 ms into the group latency, so the whole
  // group, the wired output included, was re-timed and resynced several times a second (28 resyncs on the
  // laptop's own sound card) and every output flapped between locked and degraded.
  SimRig rig;
  auto bt_cfg = jittery("bt", 48000, 0, 30, 1);
  bt_cfg.graph_delay = 200ms;
  bt_cfg.graph_delay_jitter = 8ms;
  rig.add(bt_cfg);
  rig.add(jittery("wired", 48000, 0, 30, 2));
  rig.ramp_source();
  rig.start();
  rig.run_for(10s);
  const auto group = rig.engine().status().group_latency;
  const auto wired_resyncs = rig.engine().output(DeviceId{"wired"})->resyncs;
  const auto bt_resyncs = rig.engine().output(DeviceId{"bt"})->resyncs;
  SkewStats stats;
  bool wired_stayed_locked = true;
  rig.run_for(30s, [&] {
    if (rig.clock().now().time_since_epoch() % 100ms != 0ms) return;
    stats.add(rig.skew_now());
    wired_stayed_locked &= rig.engine().output(DeviceId{"wired"})->state == engine::OutputState::kLocked;
  });
  const auto bs = rig.engine().output(DeviceId{"bt"});
  INFO("worst skew " << stats.worst << " bt err " << bs->sync_error_ms << " trim " << bs->trim_ppm << " rs "
                     << bs->resyncs);
  REQUIRE(rig.engine().status().group_latency == group);
  REQUIRE(rig.engine().output(DeviceId{"wired"})->resyncs == wired_resyncs);
  REQUIRE(wired_stayed_locked);
  REQUIRE(bs->resyncs == bt_resyncs);
  REQUIRE(bs->state == engine::OutputState::kLocked);
  REQUIRE(stats.worst < 2.0);
}

namespace {
// A Bluetooth output as BlueALSA's plugin presents it: a codec and transport delay after the buffer, and a
// transfer thread that sometimes falls 90 ms behind and then catches up at once.
FakeOutputConfig late_transfer(const std::string& id, device::DeviceKind kind, TimePoint from,
                               std::uint32_t seed) {
  auto c = jittery(id, 48000, 0, 30, seed);
  c.info.kind = kind;
  c.graph_delay = 150ms;
  for (int i = 0; i < 20; ++i) c.pointer_freezes.emplace_back(from + i * 3s, 90ms);
  return c;
}
}  // namespace

TEST_CASE("xrun_01_bluetooth_rides_out_a_late_transfer_thread", "[sim][regression]") {
  // Found on real hardware (2026-11-26): Bluetooth earbuds underran under load, and every underrun put
  // them audibly out of step until they were calibrated again. BlueALSA's plugin thread (normal priority)
  // fell behind, then drained the 40 ms every output kept queued in one burst. A Bluetooth output now keeps
  // the proof of concept's cushion, and rides out a 90 ms stall with no underrun.
  SimRig rig;
  const TimePoint from = rig.clock().now() + 5s;
  auto& bt = rig.add(late_transfer("bt", device::DeviceKind::kBluetooth, from, 1));
  rig.add(jittery("wired", 48000, 0, 30, 2));
  rig.ramp_source();
  rig.start();
  rig.run_for(65s);
  const auto s = rig.engine().output(DeviceId{"bt"});
  INFO("xruns " << bt.xruns() << " resyncs " << s->resyncs << " queued " << s->queued_ms);
  REQUIRE(bt.xruns() == 0);
  REQUIRE(s->state == engine::OutputState::kLocked);
}

TEST_CASE("xrun_01b_the_same_stall_underruns_a_shallow_buffer", "[sim][regression]") {
  // The control for xrun_01: with the 40 ms a wired output keeps, the same stalls do underrun, so the
  // test above measures the cushion, not a stall too short to matter.
  SimRig rig;
  const TimePoint from = rig.clock().now() + 5s;
  auto& shallow = rig.add(late_transfer("shallow", device::DeviceKind::kUsb, from, 1));
  rig.ramp_source();
  rig.start();
  rig.run_for(65s);
  REQUIRE(shallow.xruns() > 0);
}

TEST_CASE("xrun_02_one_outputs_delay_moving_moves_no_other_output", "[sim][regression]") {
  // Found on real hardware (2026-11-26): after the earbuds underran, BlueALSA reported a different delay
  // for them; the group latency followed it down and up again, and each change made every output jump,
  // so the wired outputs, which had done nothing wrong, resynced over and over (Speakers 25 to 43 in ten
  // seconds). While playing the group latency now only grows, and only when it no longer covers a device.
  SimRig rig;
  auto bt_cfg = jittery("bt", 48000, 0, 30, 1);
  bt_cfg.info.kind = device::DeviceKind::kBluetooth;
  bt_cfg.graph_delay = 150ms;
  auto& bt = rig.add(bt_cfg);
  rig.add(jittery("a", 48000, 0, 30, 2));
  rig.add(jittery("b", 48000, 0, 30, 3));
  rig.ramp_source();
  rig.start();
  rig.run_for(10s);
  const auto g0 = rig.engine().status().group_latency;
  const auto a0 = rig.engine().output(DeviceId{"a"})->resyncs;
  const auto b0 = rig.engine().output(DeviceId{"b"})->resyncs;
  // The delay drops (the stream restarted with an empty FIFO), then comes back.
  bt.set_graph_delay(110ms);
  rig.run_for(10s);
  bt.set_graph_delay(150ms);
  rig.run_for(10s);
  INFO("G " << to_ms(g0) << " -> " << to_ms(rig.engine().status().group_latency));
  REQUIRE(rig.engine().status().group_latency == g0);
  REQUIRE(rig.engine().output(DeviceId{"a"})->resyncs == a0);
  REQUIRE(rig.engine().output(DeviceId{"b"})->resyncs == b0);
  // A delay that really outgrows the group latency moves it once, with a margin, not at every wobble.
  bt.set_graph_delay(200ms);
  rig.run_for(10s);
  const auto g1 = rig.engine().status().group_latency;
  REQUIRE(g1 > g0);
  REQUIRE(rig.engine().output(DeviceId{"a"})->resyncs - a0 <= 1);
  REQUIRE(rig.engine().output(DeviceId{"b"})->resyncs - b0 <= 1);
  bt.set_graph_delay(210ms);  // within the margin: no move
  rig.run_for(10s);
  REQUIRE(rig.engine().status().group_latency == g1);
  REQUIRE(rig.engine().output(DeviceId{"a"})->state == engine::OutputState::kLocked);
}
