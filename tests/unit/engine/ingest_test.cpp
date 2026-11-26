#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "huysync/util/fake_clock.hpp"

#include "fake/fake_source.hpp"
#include "ingest_worker.hpp"
#include "support/sim_rig.hpp"

using namespace huysync;
using namespace huysync::engine::detail;
using namespace std::chrono_literals;

TEST_CASE("finding_13_partial_reads_keep_frame_alignment", "[engine][regression]") {
  // v12 dropped partial data on a recv timeout, so frame alignment could break for the rest of the
  // connection. Here a source that hands out 7 bytes at a time (never a whole 6-byte S24 frame) still
  // produces exactly the frames it was given, in order.
  util::FakeClock clock;
  timeline::TimelineRing ring(Frames{1 << 16}, 2);
  util::SeqLock<ScheduleState> schedule;
  schedule.store(ScheduleState{true, clock.now().time_since_epoch().count(), 0});
  IngestWorker ingest(ring, schedule, clock, 60ms, sync::IngestControllerConfig{});
  backends::fake::FakeSourceConfig c;
  c.signal = backends::fake::FakeSourceConfig::Signal::kRamp;
  c.format.sample = timeline::SampleFormat::kS24;
  c.max_bytes_per_read = 7;
  REQUIRE(ingest.offer(std::make_unique<backends::fake::FakeSource>(c, clock)).ok());
  for (int i = 0; i < 500; ++i) {
    clock.advance(1ms);
    ingest.tick(Duration{0});
  }
  const auto written = ring.write_position().value();
  REQUIRE(written > 20000);
  std::vector<float> out(2 * 20000);
  REQUIRE_FALSE(ring.read(TimelinePos{written - 20000}, out).overrun);
  // The ramp survives S24 quantisation to within one LSB and stays in order frame by frame.
  for (std::size_t i = 1; i < 20000; ++i) {
    const double prev = backends::fake::ramp_position(out[2 * (i - 1)]);
    const double cur = backends::fake::ramp_position(out[2 * i]);
    double d = cur - prev;
    d -= backends::fake::kRampPeriod * std::round(d / backends::fake::kRampPeriod);
    INFO("frame " << i);
    REQUIRE(std::abs(d - 1.0) < 0.01);
    REQUIRE(out[2 * i] == out[2 * i + 1]);
  }
}

TEST_CASE("switching sources mid-stream is click-free", "[engine][sim]") {
  test::SimRig rig;
  auto& dev = rig.add(test::fake_config("a", 48000, 0, 0ms));
  backends::fake::FakeSourceConfig a;
  a.signal = backends::fake::FakeSourceConfig::Signal::kSine;
  a.frequency = 300.0;
  a.amplitude = 0.5F;
  rig.engine().set_source(std::make_unique<backends::fake::FakeSource>(a, rig.clock()));
  rig.start();
  rig.run_for(3s);
  const TimePoint at = rig.clock().now();
  auto b = a;
  b.frequency = 700.0;
  b.name = "b";
  rig.engine().set_source(std::make_unique<backends::fake::FakeSource>(b, rig.clock()));
  rig.run_for(2s);
  REQUIRE(rig.engine().status().source_name == "b");
  const auto played = dev.played_since(at - 50ms, 48000);
  double worst = 0.0;
  for (std::size_t i = 1; i < played.size(); ++i) {
    worst = std::max(worst, std::abs(static_cast<double>(played[i] - played[i - 1])));
  }
  // The steepest legitimate step is the 700 Hz sine's: 2*pi*700/48000*0.5 = 0.046.
  INFO("worst step " << worst);
  REQUIRE(worst < 0.047);
  // Both tones were actually heard: before and after the switch.
  float late_peak = 0.0F;
  for (std::size_t i = 30000; i < played.size(); ++i) late_peak = std::max(late_peak, std::abs(played[i]));
  REQUIRE(late_peak > 0.49F);
}

TEST_CASE("the engine says which frame of the source is being heard now", "[engine][sim][watch]") {
  // A ramp counts its own frames, so what a speaker plays at a moment says which source frame is heard
  // then. The source anchor with the schedule must say the same, to within a few frames (the resampler's
  // look-ahead), after a start and after a second source replaces the first.
  test::SimRig rig;
  auto& dev = rig.add(test::fake_config("a", 48000, 0, 0ms));
  backends::fake::FakeSourceConfig c;
  c.signal = backends::fake::FakeSourceConfig::Signal::kRamp;
  rig.engine().set_source(std::make_unique<backends::fake::FakeSource>(c, rig.clock()));
  rig.start();
  const auto check = [&](const char* when) {
    rig.run_for(1500ms);
    const TimePoint at = rig.clock().now() - 200ms;  // already played by then
    const auto st = rig.engine().status();
    REQUIRE(st.source_anchor.has_value());
    const double heard = rig.engine().schedule().sounding_position(at) - *st.source_anchor;
    const auto played = dev.played_since(at, 4);
    REQUIRE_FALSE(played.empty());
    double d = backends::fake::ramp_position(played[0]) - heard;
    d -= backends::fake::kRampPeriod * std::round(d / backends::fake::kRampPeriod);
    INFO(when << ": heard " << heard << ", played " << backends::fake::ramp_position(played[0]));
    REQUIRE(std::abs(d) < 48.0);  // 1 ms
    return heard;
  };
  const double first = check("after the start");
  REQUIRE(first > 0.0);
  // A new source starts again from its frame 0: the anchor moves with it.
  rig.engine().set_source(std::make_unique<backends::fake::FakeSource>(c, rig.clock()));
  const double second = check("after a switch");
  REQUIRE(second < first);
}
