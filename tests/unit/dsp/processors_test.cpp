#include "huysync/dsp/processors.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "huysync/dsp/biquad_eq.hpp"
#include "huysync/dsp/output_chain.hpp"

#include "support/sine_fetcher.hpp"

using namespace huysync;
using namespace huysync::dsp;

namespace {
std::vector<float> dc(std::size_t frames, float v) { return std::vector<float>(frames * 2, v); }

double max_abs(const std::vector<float>& s) {
  double worst = 0.0;
  for (float v : s) worst = std::max(worst, static_cast<double>(std::abs(v)));
  return worst;
}

double max_step(const std::vector<float>& s) {
  double worst = 0.0;
  for (std::size_t i = 2; i < s.size(); i += 2) {
    worst = std::max(worst, std::abs(static_cast<double>(s[i] - s[i - 2])));
  }
  return worst;
}

}  // namespace

TEST_CASE("unity gain path is bit-transparent", "[dsp]") {
  GainRamp g;
  SoftLimiter lim;
  BiquadEq eq;
  std::vector<float> s{0.1F, -0.3F, 0.88F, -0.88F, 1e-7F, 0.5F};
  auto copy = s;
  g.process(copy);
  eq.process(copy);
  lim.process(copy);
  REQUIRE(copy == s);
}

TEST_CASE("limiter never exceeds full scale", "[dsp]") {
  SoftLimiter lim;
  for (float x : {0.0F, 0.5F, 0.89F, 0.9F, 1.0F, 1.5F, 4.0F, 100.0F, 1e30F, -2.0F, -1e30F}) {
    const float y = lim.apply(x);
    REQUIRE(std::abs(y) < 1.0F);
    REQUIRE((x >= 0.0F) == (y >= 0.0F));
  }
  REQUIRE(lim.apply(INFINITY) == 0.0F);
  // Monotonic above the knee.
  REQUIRE(lim.apply(1.2F) < lim.apply(1.5F));
}

TEST_CASE("finding_17_gain_is_ramped_and_limited", "[dsp][regression]") {
  // v12 applied gain instantly and hard-clipped. A jump from 0 to 4x on a 0.5 DC signal must ramp over
  // 20 ms (960 frames) with no step above (2.0 / 960) per frame, and the output never reaches full scale.
  GainRamp g;
  SoftLimiter lim;
  g.set_target(0.0F);
  auto warm = dc(2000, 0.5F);
  g.process(warm);
  auto s = dc(3000, 0.5F);
  g.set_target(4.0F);
  g.process(s);
  lim.process(s);
  REQUIRE(max_step(s) <= 2.0 / 960.0 + 1e-6);
  for (float v : s) REQUIRE(v < 1.0F);
  REQUIRE_FALSE(g.ramping());
  REQUIRE(g.current() == 4.0F);
}

TEST_CASE("EQ change is crossfaded", "[dsp]") {
  // A 1 kHz sine at 0.25 through a +12 dB peaking band switched on: the change spreads over 20 ms, so no
  // adjacent-sample step exceeds what the boosted sine itself produces.
  BiquadEq eq;
  test::SineFetcher src(1000.0, 0.25F);
  std::vector<float> s(2 * 4800);
  src.fetch(s);
  EqSettings settings;
  settings.bands[0] = EqBand{true, BandType::kPeaking, 1000.0F, 1.0F, 12.0F};
  REQUIRE(validate(settings).ok());
  eq.process(std::span<float>(s).first(2 * 1000));
  eq.set(settings);
  eq.process(std::span<float>(s).subspan(2 * 1000));
  const double boosted_slope = 2.0 * std::numbers::pi * 1000.0 / 48000.0 * 0.25 * std::pow(10.0, 12.0 / 20.0);
  REQUIRE(max_step(s) < boosted_slope * 1.1);
  // After the fade the band is fully in: amplitude about 4x.
  float peak = 0.0F;
  for (std::size_t i = 2 * 3000; i < s.size(); i += 2) peak = std::max(peak, std::abs(s[i]));
  REQUIRE(std::abs(peak - 0.25F * 3.981F) < 0.05F);
}

TEST_CASE("EQ settings are validated", "[dsp]") {
  EqSettings s;
  s.bands[3] = EqBand{true, BandType::kHighShelf, 30000.0F, 0.7F, 3.0F};
  REQUIRE_FALSE(validate(s).ok());
  s.bands[3].frequency_hz = 8000.0F;
  s.bands[3].gain_db = 40.0F;
  REQUIRE_FALSE(validate(s).ok());
  s.bands[3].gain_db = 3.0F;
  REQUIRE(validate(s).ok());
  REQUIRE(band_type_from_string("low_shelf") == BandType::kLowShelf);
}

TEST_CASE("dither quantises to the device grid", "[dsp]") {
  Dither d(16, 99);
  std::vector<float> s(1000, 0.123456F);
  d.process(s);
  for (float v : s) {
    const float q = v * 32768.0F;
    REQUIRE(q == std::nearbyint(q));
    REQUIRE(std::abs(v - 0.123456F) < 3.0F / 32768.0F);
  }
  Dither off(0);
  std::vector<float> t{0.3F};
  off.process(t);
  REQUIRE(t[0] == 0.3F);
}

TEST_CASE("finding_16_offset_change_does_not_click", "[dsp][regression]") {
  // In v12 an offset change resized a delay line mid-stream. Here an offset change is slewed by the
  // resampler: shifting a 1 kHz sine by 20 ms at the 0.5 % catch-up rate produces no sample step larger
  // than the sine's own slope at the shifted pitch.
  ChainConfig cfg;
  OutputChain chain(cfg);
  test::SineFetcher src(1000.0, 0.5F);
  std::vector<float> out(2 * 480);
  std::vector<float> all;
  const double start = chain.position();
  for (int b = 0; b < 1200; ++b) {  // 12 s
    const bool slewing = chain.position() - start - b * 480.0 < 0.020 * 48000.0;
    chain.set_ratio(slewing && b > 50 ? 1.005 : 1.0);
    chain.render(out, src);
    all.insert(all.end(), out.begin(), out.end());
  }
  // The 20 ms (960-frame) offset was applied in full ...
  REQUIRE(std::abs((chain.position() - start - 1200.0 * 480.0) - 960.0) < 3.0);
  // ... with no click.
  const double slope = 2.0 * std::numbers::pi * 1000.0 / 48000.0 * 0.5 * 1.005;
  REQUIRE(max_step(all) < slope * 1.01);
}

TEST_CASE("a gain jump takes effect at once and ends any ramp", "[dsp]") {
  GainRamp g;
  g.set_target(0.25F);
  REQUIRE(g.ramping());
  g.jump(0.0F);
  REQUIRE_FALSE(g.ramping());
  REQUIRE(g.current() == 0.0F);
  auto s = dc(8, 0.5F);
  g.process(s);
  for (float v : s) REQUIRE(v == 0.0F);
  g.jump(NAN);  // not a gain: ignored
  REQUIRE(g.current() == 0.0F);
}

TEST_CASE("a chain fades in from silence over the configured time, then is transparent", "[dsp]") {
  ChainConfig cfg;
  cfg.fade_in_ms = 300.0;
  OutputChain chain(cfg);
  test::SineFetcher src(1000.0, 0.5F);
  std::vector<float> out(2 * 480);
  for (int b = 0; b < 20; ++b) chain.render(out, src);  // settled, no fade asked for yet
  REQUIRE_FALSE(chain.fading());
  REQUIRE(max_abs(out) > 0.49);

  chain.fade_in();
  REQUIRE(chain.fading());
  std::vector<double> peaks;  // one per 10 ms block
  for (int b = 0; b < 40; ++b) {
    chain.render(out, src);
    // The second half of the block: the first frames after fade_in() are still the resampler's history.
    peaks.push_back(max_abs(std::vector<float>(out.begin() + 480, out.end())));
  }
  REQUIRE(peaks[0] < 0.03);                                               // starts from silence
  for (std::size_t i = 1; i < 30; ++i) REQUIRE(peaks[i] > peaks[i - 1]);  // rises all the way
  REQUIRE(peaks[14] > 0.2);
  REQUIRE(peaks[14] < 0.3);   // half way after 150 ms: linear
  REQUIRE(peaks[31] > 0.49);  // full level once 300 ms have passed
  REQUIRE_FALSE(chain.fading());
}

TEST_CASE("without a fade time, fade_in changes nothing", "[dsp]") {
  OutputChain plain{ChainConfig{}};
  OutputChain asked{ChainConfig{}};
  test::SineFetcher a(1000.0, 0.5F);
  test::SineFetcher b(1000.0, 0.5F);
  std::vector<float> x(2 * 480);
  std::vector<float> y(2 * 480);
  for (int i = 0; i < 10; ++i) {
    if (i == 3) asked.fade_in();
    plain.render(x, a);
    asked.render(y, b);
    REQUIRE(x == y);
  }
  REQUIRE_FALSE(asked.fading());
}

TEST_CASE("nothing over full scale leaves the chain, even after resampling a limited signal", "[dsp]") {
  for (const double device_rate : {48000.0, 44100.0, 96000.0}) {
    ChainConfig cfg;
    cfg.device_rate = device_rate;
    cfg.quality = ResamplerQuality::kBest;
    OutputChain chain(cfg);
    ChainParams p;
    p.gain = 8.0F;  // +18 dB on a -1 dBFS tone: the limiter works hard
    chain.set_params(p);
    test::SineFetcher src(997.0, 0.89F);
    std::vector<float> out(2 * 480);
    float peak = 0.0F;
    for (int block = 0; block < 400; ++block) {
      chain.render(out, src);
      for (const float v : out) peak = std::max(peak, std::abs(v));
    }
    INFO("device rate " << device_rate << ": peak " << peak);
    REQUIRE(peak > 0.89F);
    REQUIRE(peak <= 1.0F);
  }
}
