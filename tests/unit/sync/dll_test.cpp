#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <vector>

#include "huysync/sync/delay_locked_loop.hpp"

using namespace huysync;
using namespace huysync::sync;

namespace {
TimePoint at(double s) { return TimePoint{from_seconds(s)}; }

struct DllRun {
  double rms_raw_ms = 0.0;
  double rms_filtered_ms = 0.0;
  double rate_error_ppm = 0.0;
};

// Feeds a device consuming at nominal*(1+ppm) with timestamps carrying uniform jitter of +/-jitter_ms.
DllRun run(double ppm, double jitter_ms, double seconds, DllConfig cfg = {}) {
  const double nominal = 48000.0;
  const double f = nominal * (1.0 + ppm * 1e-6);
  DelayLockedLoop dll(SampleRate{48000}, cfg);
  std::mt19937 rng(1234);
  std::uniform_real_distribution<double> jit(-jitter_ms * 1e-3, jitter_ms * 1e-3);
  const double t0 = 5.0;
  double raw2 = 0.0;
  double filt2 = 0.0;
  int n = 0;
  const int steps = static_cast<int>(seconds / 0.01);
  for (int i = 1; i <= steps; ++i) {
    const double t_true = t0 + i * 0.01;
    const auto frames = static_cast<std::int64_t>((t_true - t0) * f);
    const double t_frames = t0 + static_cast<double>(frames) / f;  // exact time those frames were consumed
    const double noise = jit(rng);
    dll.update(frames, at(t_frames + noise));
    if (i > steps / 2) {
      const double err = to_seconds(dll.time_of_frame(static_cast<double>(frames)) - at(t_frames));
      raw2 += noise * noise;
      filt2 += err * err;
      ++n;
    }
  }
  DllRun r;
  r.rms_raw_ms = std::sqrt(raw2 / n) * 1e3;
  r.rms_filtered_ms = std::sqrt(filt2 / n) * 1e3;
  r.rate_error_ppm = (dll.rate_hz() / f - 1.0) * 1e6;
  return r;
}
}  // namespace

TEST_CASE("DLL locks to a clean clock", "[sync]") {
  const auto r = run(0.0, 0.0, 5.0);
  REQUIRE(r.rms_filtered_ms < 0.001);
  REQUIRE(std::abs(r.rate_error_ppm) < 0.1);
}

TEST_CASE("DLL reduces wake-up jitter by a large factor", "[sync]") {
  const auto r = run(0.0, 1.0, 60.0);
  INFO("raw " << r.rms_raw_ms << " ms, filtered " << r.rms_filtered_ms << " ms");
  REQUIRE(r.rms_filtered_ms * 10.0 < r.rms_raw_ms);
}

TEST_CASE("DLL tracks a +/-200 ppm device", "[sync]") {
  for (double ppm : {200.0, -200.0}) {
    const auto r = run(ppm, 0.5, 30.0);
    INFO("ppm " << ppm << " rate error " << r.rate_error_ppm << " filtered " << r.rms_filtered_ms);
    REQUIRE(std::abs(r.rate_error_ppm) < 2.0);
    REQUIRE(r.rms_filtered_ms < 0.1);
  }
}

TEST_CASE("DLL re-locks after a discontinuity", "[sync]") {
  DelayLockedLoop dll(SampleRate{48000});
  for (int i = 0; i < 300; ++i) REQUIRE(dll.update(i * 480, at(1.0 + i * 0.01)));
  REQUIRE(dll.locked());
  // The device restarted: its frame counter went backwards.
  REQUIRE_FALSE(dll.update(0, at(3.5)));
  REQUIRE_FALSE(dll.locked());
  REQUIRE(dll.initialised());
  REQUIRE(dll.time_of_frame(0.0) == at(3.5));
}
