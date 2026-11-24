#include <catch2/catch_test_macros.hpp>

#include <array>

#include "huysync/engine/calibration_run.hpp"

#include "fake/fake_mic.hpp"
#include "support/sim_rig.hpp"

using namespace huysync;
using namespace huysync::test;
using namespace huysync::backends::fake;
using namespace std::chrono_literals;

namespace {

constexpr std::array<int, 8> kTrueLatencyMs{40, 120, 180, 250, 90, 60, 200, 150};
constexpr std::array<double, 8> kDistanceM{1.0, 2.5, 3.0, 1.5, 4.0, 2.0, 3.5, 2.2};
constexpr std::array<double, 8> kRates{48000, 44100, 48000, 44100, 96000, 48000, 44100, 48000};

struct CalRig {
  explicit CalRig(int speakers = 8, double mic_rate = 48000.0) {
    mic_cfg.rate = mic_rate;
    for (int i = 0; i < speakers; ++i) {
      const auto idx = static_cast<std::size_t>(i);
      auto c = fake_config("spk" + std::to_string(i), kRates[idx], (i % 3 - 1) * 60.0,
                           std::chrono::milliseconds(kTrueLatencyMs[idx]), static_cast<std::uint32_t>(i + 1));
      c.wake_jitter = 1ms;
      c.pointer_granularity = 1 + 7 * (i % 2);
      // The engine starts from a wrong guess: everybody at 150 ms.
      auto& f = rig.add(c, 150ms);
      RoomSource src;
      src.output = &f;
      src.distance_m = kDistanceM[idx];
      src.paths = {RoomPath{0ms, 0.5F}, RoomPath{from_ms(4.0 + i), 0.25F}};
      mic_cfg.sources.push_back(src);
    }
  }
  // Runs a calibration to completion, stepping virtual time.
  engine::CalibrationReport calibrate(engine::CalibrationPlan plan = {}) {
    FakeMic mic(mic_cfg, rig.clock());
    std::vector<DeviceId> ids;
    for (const auto* f : rig.fakes()) ids.push_back(f->info().id);
    engine::CalibrationRun run(rig.engine(), mic, rig.clock(), ids, plan);
    REQUIRE(run.start().ok());
    bool done = false;
    for (int ms = 0; ms < 120000 && !done; ++ms) {
      rig.clock().advance(1ms);
      rig.engine().step();
      if (ms % 10 == 0) {
        auto r = run.step();
        REQUIRE(r.ok());
        done = *r;
      }
    }
    REQUIRE(done);
    return run.finish();
  }
  void apply(const engine::CalibrationReport& r) {
    for (const auto& d : r.devices) {
      if (d.ok) REQUIRE(rig.engine().set_downstream_latency(d.id, d.measured).ok());
    }
  }
  // Skew at the microphone: each speaker's sound delayed by its travel time.
  std::optional<double> skew_at_mic(TimePoint t) {
    std::vector<double> pos;
    for (std::size_t i = 0; i < rig.fakes().size(); ++i) {
      const auto p = SimRig::position(*rig.fakes()[i], t - FakeMic::propagation(kDistanceM[i]));
      if (!p) return std::nullopt;
      pos.push_back(*p);
    }
    double lo = 0.0;
    double hi = 0.0;
    for (double p : pos) {
      double d = p - pos[0];
      d -= kRampPeriod * std::round(d / kRampPeriod);
      lo = std::min(lo, d);
      hi = std::max(hi, d);
    }
    return (hi - lo) / 48.0;
  }
  double truth_ms(std::size_t i) const {
    return kTrueLatencyMs[i] + to_ms(FakeMic::propagation(kDistanceM[i]));
  }

  SimRig rig;
  FakeMicConfig mic_cfg;
};

}  // namespace

TEST_CASE("clean room: eight latency differences recovered within 0.25 ms", "[sim][calibration]") {
  CalRig c;
  c.rig.ramp_source();
  c.rig.start();
  c.rig.run_for(5s);
  const auto report = c.calibrate();
  REQUIRE(report.ok);
  REQUIRE(report.devices.size() == 8);
  for (const auto& d : report.devices) {
    INFO(d.id.str() << ": " << d.reason << " ptf " << d.peak_to_floor_db);
    REQUIRE(d.ok);
  }
  // Differences relative to speaker 0 against the configured truth (latency + travel).
  const double m0 = to_ms(report.devices[0].measured);
  for (std::size_t i = 1; i < 8; ++i) {
    const double got = to_ms(report.devices[i].measured) - m0;
    const double want = c.truth_ms(i) - c.truth_ms(0);
    INFO(report.devices[i].id.str() << " got " << got << " want " << want);
    REQUIRE(std::abs(got - want) < 0.25);
  }
}

TEST_CASE("end to end: unknown latencies, calibrate, then skew under 2 ms at the listening position",
          "[sim][calibration]") {
  CalRig c;
  c.rig.ramp_source();
  c.rig.start();
  c.rig.run_for(5s);
  const auto before = c.skew_at_mic(c.rig.clock().now() - 2ms);
  REQUIRE(before.has_value());
  REQUIRE(*before > 50.0);  // the wrong guesses are far apart
  const auto report = c.calibrate();
  c.apply(report);
  c.rig.run_for(10s);
  SkewStats stats;
  c.rig.run_for(10s, [&] {
    if (c.rig.clock().now().time_since_epoch() % 100ms == 0ms)
      stats.add(c.skew_at_mic(c.rig.clock().now() - 2ms));
  });
  INFO("skew before " << *before << " ms, after worst " << stats.worst << " ms");
  REQUIRE(stats.samples > 90);
  REQUIRE(stats.worst < 2.0);
}

TEST_CASE("a reflection 6 dB louder than the direct path does not win", "[sim][calibration]") {
  CalRig c(3);
  for (auto& s : c.mic_cfg.sources)
    s.paths = {RoomPath{0ms, 0.2F}, RoomPath{3ms, 0.4F}, RoomPath{9ms, 0.15F}};
  c.rig.ramp_source();
  c.rig.start();
  c.rig.run_for(5s);
  const auto report = c.calibrate();
  for (std::size_t i = 0; i < 3; ++i) {
    INFO(report.devices[i].reason);
    REQUIRE(report.devices[i].ok);
  }
  const double got = to_ms(report.devices[2].measured) - to_ms(report.devices[0].measured);
  REQUIRE(std::abs(got - (c.truth_ms(2) - c.truth_ms(0))) < 0.25);
}

TEST_CASE("low SNR, a silent speaker or a clipped recording are rejected", "[sim][calibration]") {
  SECTION("silent speaker") {
    CalRig c(3);
    c.mic_cfg.sources[1].paths.assign(1,
                                      RoomPath{0ms, 0.0F});  // GCC 13 -Warray-bounds false positive on ={x}
    c.rig.ramp_source();
    c.rig.start();
    c.rig.run_for(5s);
    const auto r = c.calibrate();
    REQUIRE(r.devices[0].ok);
    INFO("silent: error " << r.devices[1].error_ms << " ptf " << r.devices[1].peak_to_floor_db << " spread "
                          << r.devices[1].spread_ms);
    REQUIRE_FALSE(r.devices[1].ok);
    REQUIRE(r.devices[1].measured == Duration{0});
    REQUIRE_FALSE(r.devices[1].reason.empty());
  }
  SECTION("noise far above the sweep") {
    CalRig c(2);
    c.mic_cfg.noise_rms = 2.0;
    c.mic_cfg.input_gain = 0.2F;
    c.rig.ramp_source();
    c.rig.start();
    c.rig.run_for(5s);
    const auto r = c.calibrate();
    REQUIRE_FALSE(r.ok);
  }
  SECTION("clipped recording") {
    CalRig c(2);
    c.mic_cfg.input_gain = 20.0F;
    c.rig.ramp_source();
    c.rig.start();
    c.rig.run_for(5s);
    const auto r = c.calibrate();
    REQUIRE_FALSE(r.ok);
    REQUIRE(r.devices[0].reason.find("clipped") != std::string::npos);
  }
}

TEST_CASE("programme audio playing during the sweep, ducked, stays within tolerance", "[sim][calibration]") {
  CalRig c(4);
  FakeSourceConfig music;
  music.signal = FakeSourceConfig::Signal::kSine;
  music.frequency = 1234.0;
  music.amplitude = 0.6F;
  c.rig.engine().set_source(std::make_unique<FakeSource>(music, c.rig.clock()));
  c.rig.start();
  c.rig.run_for(5s);
  const float gain_before = c.rig.engine().master_gain();
  const auto report = c.calibrate();
  REQUIRE(c.rig.engine().master_gain() == gain_before);  // the duck is undone
  for (std::size_t i = 0; i < 4; ++i) {
    INFO(report.devices[i].reason);
    REQUIRE(report.devices[i].ok);
  }
  for (std::size_t i = 1; i < 4; ++i) {
    const double got = to_ms(report.devices[i].measured) - to_ms(report.devices[0].measured);
    REQUIRE(std::abs(got - (c.truth_ms(i) - c.truth_ms(0))) < 0.25);
  }
}

TEST_CASE("a 44.1 kHz microphone is handled", "[sim][calibration]") {
  CalRig c(3, 44100.0);
  c.mic_cfg.lowpass_hz = 12000.0;
  c.rig.ramp_source();
  c.rig.start();
  c.rig.run_for(5s);
  const auto report = c.calibrate();
  REQUIRE(report.mic_rate == 44100.0);
  for (std::size_t i = 1; i < 3; ++i) {
    INFO(report.devices[i].reason);
    REQUIRE(report.devices[i].ok);
    const double got = to_ms(report.devices[i].measured) - to_ms(report.devices[0].measured);
    REQUIRE(std::abs(got - (c.truth_ms(i) - c.truth_ms(0))) < 0.25);
  }
}

TEST_CASE("a microphone with its own clock and jittery timestamps measures the same every time",
          "[sim][calibration]") {
  // Seen on a laptop (2026-11-24): each run's three sweeps drifted 0.05 ms apart, and the same headphones
  // measured anywhere from 0.68 to 1.84 ms across runs. The microphone's crystal runs a few tens of ppm
  // off and its chunk timestamps jitter; the recording is now placed by a line fitted through all of them.
  CalRig c(3);
  c.rig.ramp_source();
  c.rig.start();
  c.rig.run_for(5s);
  auto measure = [&](std::uint32_t seed) {
    c.mic_cfg.seed = seed;
    const auto report = c.calibrate();
    REQUIRE(report.ok);
    std::vector<double> measured;
    for (const auto& d : report.devices) {
      INFO(d.id.str() << ": " << d.reason << " spread " << d.spread_ms);
      REQUIRE(d.ok);
      REQUIRE(d.spread_ms < 0.1);  // the repeats of one run do not drift apart
      measured.push_back(to_ms(d.measured));
    }
    return measured;
  };
  const auto ideal = measure(39);  // a perfect microphone: what the rig itself gives
  c.mic_cfg.clock_ppm = 25.0;
  c.mic_cfg.stamp_jitter = 500us;
  for (std::uint32_t run = 0; run < 3; ++run) {
    const auto got = measure(40 + run);
    for (std::size_t i = 0; i < got.size(); ++i) {
      INFO("run " << run << " speaker " << i << " got " << got[i] << " ideal " << ideal[i]);
      REQUIRE(std::abs(got[i] - ideal[i]) < 0.05);
    }
  }
}
