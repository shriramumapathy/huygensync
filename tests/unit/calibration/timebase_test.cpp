#include "huysync/calibration/timebase.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <vector>

using namespace huysync::calibration;

namespace {

// Chunks of 4800 frames from a microphone whose clock runs `ppm` fast, each stamped with uniform jitter.
std::vector<TimeStamp> stamps(double ppm, double jitter_s, double start_s, int chunks, std::uint32_t seed) {
  const double rate = 48000.0 * (1.0 + ppm * 1e-6);
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> j(-jitter_s, jitter_s);
  std::vector<TimeStamp> out;
  for (int i = 0; i < chunks; ++i) {
    const double frame = 4800.0 * i;
    out.push_back({frame, start_s + frame / rate + j(rng)});
  }
  return out;
}

}  // namespace

TEST_CASE("timebase_01_a_fast_microphone_clock_and_jittery_stamps_are_fitted", "[calibration]") {
  // What a laptop showed (2026-11-24): repeats drifting about 0.05 ms apart, and the measured lag
  // wandering by up to a millisecond from run to run.
  const auto s = stamps(25.0, 0.5e-3, 3.25, 120, 3);
  const auto t = fit_timebase(s, 48000.0);
  REQUIRE(t.fitted);
  const double ppm = (1.0 / (t.seconds_per_frame * 48000.0) - 1.0) * 1e6;
  INFO("ppm " << ppm << " offset " << t.offset_s << " rms " << t.residual_rms_s);
  REQUIRE(std::abs(ppm - 25.0) < 10.0);  // 120 stamps jittering by 0.5 ms pin the rate to about 8 ppm
  // A frame ten seconds in is placed within 0.05 ms, though each stamp alone is off by up to 0.5 ms.
  const double frame = 480000.0;
  const double truth = 3.25 + frame / (48000.0 * (1.0 + 25e-6));
  REQUIRE(std::abs(t.at(frame) - truth) < 0.05e-3);
  // Counting at the nominal rate, as before, drifts 0.25 ms by then even from a perfect first stamp.
  const double nominal = 3.25 + frame / 48000.0;
  REQUIRE(std::abs(nominal - truth) > 0.2e-3);
}

TEST_CASE("timebase_02_a_stamp_that_caught_a_hiccup_is_left_out", "[calibration]") {
  auto s = stamps(0.0, 0.05e-3, 1.0, 60, 4);
  s[30].seconds += 8e-3;  // the reader was scheduled late once
  const auto t = fit_timebase(s, 48000.0);
  REQUIRE(t.fitted);
  REQUIRE(std::abs(t.at(4800.0 * 30) - (1.0 + 3.0)) < 0.03e-3);
}

TEST_CASE("timebase_03_too_few_stamps_or_an_unbelievable_rate_keep_the_nominal_rate", "[calibration]") {
  const auto few = fit_timebase(stamps(25.0, 0.0, 2.0, 3, 5), 48000.0);
  REQUIRE_FALSE(few.fitted);
  REQUIRE(few.seconds_per_frame == 1.0 / 48000.0);
  REQUIRE(std::abs(few.at(0.0) - 2.0) < 1e-4);
  // 1 % off is a wrong nominal rate, not a crystal: the rate is not believed, the offset still fitted.
  const auto wild = fit_timebase(stamps(10000.0, 0.0, 2.0, 50, 6), 48000.0);
  REQUIRE(wild.seconds_per_frame == 1.0 / 48000.0);
  REQUIRE(fit_timebase({}, 48000.0).seconds_per_frame == 1.0 / 48000.0);
}
