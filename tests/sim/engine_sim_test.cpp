#include <catch2/catch_test_macros.hpp>

#include <array>

#include "support/sim_rig.hpp"

using namespace huysync;
using namespace huysync::test;
using namespace std::chrono_literals;

namespace {

// Eight outputs with different native rates, clock errors, downstream latencies, jitter and pointer steps.
void add_eight(SimRig& rig) {
  const std::array<double, 8> rates{48000, 44100, 48000, 44100, 96000, 48000, 44100, 48000};
  const std::array<double, 8> ppm{80, -120, 0, 200, -60, 30, -200, 100};
  const std::array<int, 8> lat_ms{40, 120, 180, 250, 90, 60, 200, 150};
  const std::array<std::int64_t, 8> gran{1, 16, 1, 32, 8, 1, 16, 4};
  for (std::size_t i = 0; i < 8; ++i) {
    auto c = fake_config("out" + std::to_string(i), rates[i], ppm[i], std::chrono::milliseconds(lat_ms[i]),
                         static_cast<std::uint32_t>(i + 1));
    c.wake_jitter = 2ms;
    c.timestamp_jitter = 300us;
    c.pointer_granularity = gran[i];
    rig.add(c);
  }
}

bool all_locked(engine::Engine& e) {
  for (const auto& o : e.outputs()) {
    if (o.state != engine::OutputState::kLocked) return false;
  }
  return true;
}

}  // namespace

TEST_CASE("eight different outputs converge and stay within 2 ms", "[sim]") {
  SimRig rig;
  add_eight(rig);
  rig.ramp_source();
  rig.start();
  rig.run_for(10s);
  REQUIRE(all_locked(rig.engine()));
  SkewStats stats;
  rig.run_for(30s, [&] {
    if (rig.clock().now().time_since_epoch() % 100ms == 0ms) stats.add(rig.skew_now());
  });
  INFO("worst skew " << stats.worst << " ms over " << stats.samples << " samples, " << stats.unmeasured
                     << " unmeasured");
  WARN("eight outputs: worst skew " << stats.worst << " ms");
  REQUIRE(stats.samples > 250);
  REQUIRE(stats.worst < 2.0);
  REQUIRE(all_locked(rig.engine()));
  for (const auto& o : rig.engine().outputs()) {
    INFO(o.id.str() << " resyncs " << o.resyncs << " xruns " << o.xruns);
    REQUIRE(o.xruns == 0);
  }
}

TEST_CASE("a source clock error of +/-100 ppm is absorbed at ingest", "[sim]") {
  for (double ppm : {100.0, -100.0}) {
    SimRig rig;
    add_eight(rig);
    rig.ramp_source(source::SourceClock::kLive, ppm, 10ms);
    rig.start();
    rig.run_for(5s);
    std::vector<std::uint64_t> resyncs_before;
    for (const auto& o : rig.engine().outputs()) resyncs_before.push_back(o.resyncs);
    SkewStats stats;
    double trim_sum = 0.0;
    int trim_n = 0;
    double worst_fill_err = 0.0;
    rig.run_for(115s, [&] {
      if (rig.clock().now().time_since_epoch() % 100ms == 0ms) {
        stats.add(rig.skew_now());
        if (rig.clock().now().time_since_epoch() > 60s) {
          const auto st = rig.engine().status();
          trim_sum += st.ingest_trim_ppm;
          ++trim_n;
          worst_fill_err = std::max(worst_fill_err, std::abs(st.ring_fill_ms - 60.0));
        }
      }
    });
    const double mean_trim = trim_sum / trim_n;
    INFO("ppm " << ppm << " mean ingest trim " << mean_trim << " ppm, worst fill error " << worst_fill_err
                << " ms, worst skew " << stats.worst);
    REQUIRE(std::abs(mean_trim - ppm) < 20.0);
    REQUIRE(worst_fill_err < 15.0);
    REQUIRE(stats.worst < 2.0);
    std::size_t i = 0;
    for (const auto& o : rig.engine().outputs())
      REQUIRE(o.resyncs == resyncs_before[i++]);  // no hard resyncs
  }
}

TEST_CASE("an output that disconnects and returns recovers within 3 s; others are unaffected", "[sim]") {
  SimRig rig;
  add_eight(rig);
  auto* victim = rig.fakes()[3];
  rig.ramp_source();
  rig.start();
  rig.run_for(10s);
  REQUIRE(all_locked(rig.engine()));
  victim->disconnect();
  const TimePoint back = rig.clock().now() + 2s;
  victim->set_reconnect_at(back);  // the fake refuses to open until then
  std::vector<FakeOutput*> others;
  for (auto* f : rig.fakes()) {
    if (f != victim) others.push_back(f);
  }
  SkewStats others_stats;
  bool saw_lost = false;
  TimePoint recovered{};
  rig.run_for(8s, [&] {
    const auto st = rig.engine().output(DeviceId{"out3"});
    if (st->state == engine::OutputState::kLost) saw_lost = true;
    if (rig.clock().now().time_since_epoch() % 50ms == 0ms) {
      others_stats.add(SimRig::skew_ms(others, rig.clock().now() - 2ms));
      if (recovered == TimePoint{} && rig.clock().now() > back && st->state == engine::OutputState::kLocked) {
        const auto all = rig.skew_now();
        if (all && *all < 2.0) recovered = rig.clock().now();
      }
    }
  });
  REQUIRE(saw_lost);
  INFO("others worst skew " << others_stats.worst << " ms; recovered " << to_seconds(recovered - back)
                            << " s after the device came back");
  REQUIRE(others_stats.worst < 2.0);
  REQUIRE(recovered != TimePoint{});
  REQUIRE(recovered - back < 3s);
  REQUIRE(rig.engine().output(DeviceId{"out3"})->reconnects >= 1);
}

TEST_CASE("an output that stalls forever is marked Lost and does not spin; others continue", "[sim]") {
  SimRig rig;
  add_eight(rig);
  auto* victim = rig.fakes()[5];
  rig.ramp_source();
  rig.start();
  rig.run_for(10s);
  victim->set_stalled(true);
  std::vector<FakeOutput*> others;
  for (auto* f : rig.fakes()) {
    if (f != victim) others.push_back(f);
  }
  SkewStats stats;
  int locked_ms = 0;
  rig.run_for(20s, [&] {
    if (rig.engine().output(DeviceId{"out5"})->state == engine::OutputState::kLocked) ++locked_ms;
    if (rig.clock().now().time_since_epoch() % 100ms == 0ms)
      stats.add(SimRig::skew_ms(others, rig.clock().now() - 2ms));
  });
  const auto st = rig.engine().output(DeviceId{"out5"});
  INFO("state " << to_string(st->state) << ", reopen attempts " << victim->opens());
  REQUIRE((st->state == engine::OutputState::kLost || st->state == engine::OutputState::kPriming));
  REQUIRE(locked_ms < 600);  // only until the stall was detected
  // Reopen attempts back off: far fewer than one per lost_timeout.
  REQUIRE(victim->opens() < 15);
  REQUIRE(stats.worst < 2.0);
}
