#include "huysync/calibration/response.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <vector>

#include "huysync/calibration/sweep.hpp"
#include "huysync/dsp/biquad_eq.hpp"
#include "huysync/dsp/response.hpp"
#include "huysync/dsp/room_correction.hpp"

using namespace huysync;
using namespace huysync::calibration;
using namespace std::chrono_literals;

TEST_CASE("a recorded sweep gives the filter it went through, within 0.3 dB", "[calibration][room]") {
  const double rate = 48000.0;
  SweepConfig c;
  c.f_start = 50.0;
  c.f_end = 16000.0;
  c.sweep = 1000ms;
  const auto sweep = make_sweep(rate, c);
  dsp::EqSettings colour;
  colour.bands[0] = dsp::EqBand{true, dsp::BandType::kPeaking, 150.0F, 2.0F, 7.0F};
  colour.bands[1] = dsp::EqBand{true, dsp::BandType::kHighShelf, 5000.0F, 0.7F, -6.0F};
  dsp::BiquadEq filter(rate, 0.0);
  filter.set(colour);
  std::vector<float> settle(2 * 4096, 0.0F);
  filter.process(settle);
  // 0.4 s of noise, the filtered sweep at a gain of 0.3, then 0.5 s of its tail and noise.
  const auto lead = static_cast<std::size_t>(0.4 * rate);
  std::vector<float> rec(lead + sweep.size() + static_cast<std::size_t>(0.5 * rate), 0.0F);
  std::mt19937 rng(5);
  std::normal_distribution<float> noise(0.0F, 1e-4F);
  for (std::size_t i = 0; i < rec.size(); ++i) {
    const float x = i >= lead && i - lead < sweep.size() ? 0.3F * sweep[i - lead] : 0.0F;
    std::array<float, 2> s{x, x};
    filter.process(s);
    rec[i] = s[0] + noise(rng);
  }
  const auto r = measure_response(rec, rate, 0.4, sweep, c.f_start, c.f_end);
  REQUIRE(r.ok);
  REQUIRE(r.hz.front() > 50.0);
  REQUIRE(r.hz.back() < 16000.0);
  std::vector<double> diff;
  for (std::size_t i = 0; i < r.hz.size(); ++i)
    diff.push_back(r.db[i] - (20.0 * std::log10(0.3) + dsp::eq_response_db(colour, r.hz[i], rate)));
  INFO("error " << dsp::deviation_db(r.hz, diff, 63.0, 12000.0) << " dB");
  REQUIRE(dsp::deviation_db(r.hz, diff, 63.0, 12000.0) <= 0.3);
  // The level between 200 Hz and 4 kHz, where the colour is near 0 dB, is about the gain.
  REQUIRE(std::abs(level_db(r) - 20.0 * std::log10(0.3)) < 1.5);

  // Averaging two equal measurements changes nothing; a failed one is left out.
  const Response bad;
  const std::vector<Response> reps{r, bad, r};
  const auto avg = average(reps);
  REQUIRE(avg.ok);
  for (std::size_t i = 0; i < r.db.size(); ++i) REQUIRE(std::abs(avg.db[i] - r.db[i]) < 1e-9);
  REQUIRE_FALSE(average(std::vector<Response>{bad}).ok);
  // A recording that ends before the sweep does is reported, not read past.
  REQUIRE_FALSE(
      measure_response(std::span<const float>(rec).first(lead + 1000), rate, 0.4, sweep, 50.0, 16000.0).ok);
}
