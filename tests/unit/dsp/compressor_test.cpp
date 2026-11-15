#include "huysync/dsp/compressor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

using namespace huysync;
using namespace huysync::dsp;

namespace {

std::vector<float> sine(double freq, double amp, double seconds, double rate = 48000.0) {
  const auto n = static_cast<std::size_t>(seconds * rate);
  std::vector<float> v(n * 2);
  for (std::size_t i = 0; i < n; ++i) {
    const auto x =
        static_cast<float>(amp * std::sin(2.0 * std::numbers::pi * freq * static_cast<double>(i) / rate));
    v[2 * i] = x;
    v[2 * i + 1] = x;
  }
  return v;
}

// Peak level in dBFS of the last `seconds` of a stereo buffer.
double tail_peak_db(const std::vector<float>& v, double seconds, double rate = 48000.0) {
  const auto n = static_cast<std::size_t>(seconds * rate) * 2;
  float peak = 0.0F;
  for (std::size_t i = v.size() - n; i < v.size(); ++i) peak = std::max(peak, std::abs(v[i]));
  return 20.0 * std::log10(peak);
}

double run_steady(const CompressorSettings& s, double input_db) {
  Compressor c;
  c.set(s);
  auto v = sine(1000.0, std::pow(10.0, input_db / 20.0), 2.0);
  for (std::size_t i = 0; i < v.size(); i += 960) {  // blocks of 10 ms, as an output renders them
    c.process(std::span<float>(v).subspan(i, std::min<std::size_t>(960, v.size() - i)));
  }
  return tail_peak_db(v, 0.5);
}

}  // namespace

TEST_CASE("the compressor's static curve is within 0.5 dB of its definition", "[dsp][compressor]") {
  for (const auto& s : {night_mode(), [] {
                          CompressorSettings h;
                          h.enabled = true;
                          h.threshold_db = -12.0F;
                          h.ratio = 10.0F;
                          h.knee_db = 0.0F;
                          h.attack_ms = 1.0F;
                          h.release_ms = 100.0F;
                          return h;
                        }()}) {
    for (double in = -60.0; in <= -1.0; in += 3.0) {
      const double out = run_steady(s, in);
      INFO("threshold " << s.threshold_db << " ratio " << s.ratio << ": in " << in << " dB, out " << out
                        << " dB, curve " << static_curve_db(s, in) << " dB");
      REQUIRE(std::abs(out - static_curve_db(s, in)) <= 0.5);
    }
  }
}

TEST_CASE("the static curve is identity below the knee, the ratio above it, and smooth in between",
          "[dsp][compressor]") {
  CompressorSettings s;
  s.enabled = true;
  s.threshold_db = -20.0F;
  s.ratio = 4.0F;
  s.knee_db = 10.0F;
  REQUIRE(static_curve_db(s, -40.0) == -40.0);
  REQUIRE(static_curve_db(s, -25.0) == -25.0);  // the knee's lower edge
  REQUIRE(std::abs(static_curve_db(s, 0.0) - (-20.0 + 20.0 / 4.0)) < 1e-9);
  REQUIRE(std::abs(static_curve_db(s, -15.0) - (-20.0 + 5.0 / 4.0)) < 1e-9);  // the knee's upper edge
  double last = static_curve_db(s, -30.0);
  for (double x = -29.9; x < -10.0; x += 0.1) {  // rising, and never steeper than 1 dB per dB
    const double y = static_curve_db(s, x);
    REQUIRE(y > last);
    REQUIRE(y - last <= 0.1 + 1e-9);
    last = y;
  }
  s.makeup_db = 6.0F;
  REQUIRE(static_curve_db(s, -40.0) == -34.0);
}

TEST_CASE("night mode brings quiet passages up and loud ones down", "[dsp][compressor]") {
  const auto s = night_mode();
  const double quiet = run_steady(s, -45.0);
  const double loud = run_steady(s, -6.0);
  REQUIRE(quiet > -45.0 + 6.0);  // up by the makeup
  REQUIRE(loud < -6.0);          // down
  // The 39 dB between them become 21 by the curve (-36 and -15 dB out).
  REQUIRE(std::abs((loud - quiet) - (static_curve_db(s, -6.0) - static_curve_db(s, -45.0))) < 0.5);
  REQUIRE(loud - quiet < 22.0);
}

TEST_CASE("a disabled compressor is bit-exact; attack is fast and release slow", "[dsp][compressor]") {
  Compressor off;
  auto v = sine(440.0, 0.9, 0.1);
  const auto before = v;
  REQUIRE(off.process(v) == 1.0F);
  REQUIRE(v == before);

  CompressorSettings s;
  s.enabled = true;
  s.threshold_db = -20.0F;
  s.ratio = 20.0F;
  s.knee_db = 0.0F;
  s.attack_ms = 5.0F;
  s.release_ms = 500.0F;
  Compressor c;
  c.set(s);
  auto quiet = sine(1000.0, 0.01, 1.0);  // -40 dB: no reduction
  REQUIRE(c.process(quiet) == 1.0F);
  auto loud = sine(1000.0, 1.0, 0.05);  // 0 dB: wants about 19 dB of reduction
  const float least = c.process(loud);
  REQUIRE(20.0 * std::log10(least) < -17.0);  // reached within 50 ms (10 attack time constants)
  // Back to quiet: 100 ms later most of the reduction is still there, 3 s later it is gone.
  auto after = sine(1000.0, 0.01, 0.1);
  c.process(after);
  REQUIRE(tail_peak_db(after, 0.01) < -40.0 - 10.0);
  auto later = sine(1000.0, 0.01, 3.0);
  c.process(later);
  REQUIRE(std::abs(tail_peak_db(later, 0.1) - (-40.0)) < 0.2);
}

TEST_CASE("compressor settings are validated", "[dsp][compressor]") {
  REQUIRE(validate(night_mode()));
  REQUIRE(validate(CompressorSettings{}));
  auto bad = night_mode();
  bad.ratio = 0.5F;
  REQUIRE_FALSE(validate(bad));
  bad = night_mode();
  bad.threshold_db = NAN;
  REQUIRE_FALSE(validate(bad));
  bad = night_mode();
  bad.release_ms = 1.0F;
  REQUIRE_FALSE(validate(bad));
  bad = night_mode();
  bad.makeup_db = 30.0F;
  REQUIRE_FALSE(validate(bad));
}
