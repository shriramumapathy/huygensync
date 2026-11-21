#include "huysync/dsp/voice.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "huysync/dsp/hearing.hpp"

using namespace huysync;
using namespace huysync::dsp;

namespace {

constexpr double kRate = 48000.0;
constexpr std::size_t kBlock = 480;

// Stereo sine: `l` and `r` scale the same sine on each side (1, 1: all mid; 1, -1: all side).
std::vector<float> sine(double hz, float l, float r, std::size_t frames, std::size_t from) {
  std::vector<float> v(frames * 2);
  for (std::size_t i = 0; i < frames; ++i) {
    const auto s = static_cast<float>(
        0.25 * std::sin(2.0 * std::numbers::pi * hz * static_cast<double>(from + i) / kRate));
    v[2 * i] = l * s;
    v[2 * i + 1] = r * s;
  }
  return v;
}

// The level change in dB of a stereo sine after `frames` frames through `p`, measured on the last 4800.
double gain_db(VoiceProcessor& p, double hz, float l, float r) {
  double in = 0.0;
  double out = 0.0;
  for (std::size_t b = 0; b < 100; ++b) {
    auto x = sine(hz, l, r, kBlock, b * kBlock);
    const auto y0 = x;
    p.process(x);
    if (b >= 90) {
      for (std::size_t i = 0; i < x.size(); ++i) {
        in += static_cast<double>(y0[i]) * y0[i];
        out += static_cast<double>(x[i]) * x[i];
      }
    }
  }
  return 10.0 * std::log10(out / in);
}

}  // namespace

TEST_CASE("voice processing off passes the signal bit-exact", "[dsp][voice]") {
  VoiceProcessor p(kRate, kBlock);
  auto x = sine(1000.0, 1.0F, 0.3F, kBlock, 0);
  const auto before = x;
  p.process(x);
  REQUIRE(x == before);
}

TEST_CASE("clearer dialogue lifts the centre's presence and lowers the sides", "[dsp][voice]") {
  VoiceProcessor p(kRate, kBlock);
  p.set(VoiceSettings{true, 1.0, false});
  REQUIRE(gain_db(p, 2500.0, 1.0F, 1.0F) == Catch::Approx(VoiceProcessor::kMaxPresenceDb).margin(0.3));
  VoiceProcessor q(kRate, kBlock);
  q.set(VoiceSettings{true, 1.0, false});
  REQUIRE(gain_db(q, 200.0, 1.0F, -1.0F) == Catch::Approx(-VoiceProcessor::kMaxSideCutDb).margin(0.3));
  VoiceProcessor half(kRate, kBlock);
  half.set(VoiceSettings{true, 0.5, false});
  REQUIRE(gain_db(half, 200.0, 1.0F, 1.0F) ==
          Catch::Approx(0.0).margin(0.3));  // low centre content: untouched
  REQUIRE_FALSE(validate(VoiceSettings{true, 1.5, false}).ok());
}

TEST_CASE("mono puts the same signal on both sides", "[dsp][voice]") {
  VoiceProcessor p(kRate, kBlock);
  p.set(VoiceSettings{false, 0.5, true});
  auto x = sine(440.0, 1.0F, 0.0F, kBlock, 0);  // left only
  p.process(x);
  for (std::size_t i = 0; i < kBlock; ++i) {
    REQUIRE(x[2 * i] == x[2 * i + 1]);
  }
}

TEST_CASE("a hearing check becomes a capped equaliser relative to the best frequency", "[dsp][hearing]") {
  const std::vector<HearingPoint> pts{{250, -70}, {1000, -72}, {2000, -60}, {4000, -40}, {8000, -50}};
  const auto eq = hearing_eq(pts);
  REQUIRE(eq.ok());
  // 1 kHz was heard best and gets no band; 250 Hz, 2 dB worse, gets 1 dB.
  int enabled = 0;
  for (const auto& b : eq->bands) enabled += b.enabled ? 1 : 0;
  REQUIRE(enabled == 4);
  REQUIRE(eq->bands[0].frequency_hz == 250.0F);
  REQUIRE(eq->bands[0].gain_db == Catch::Approx(1.0));
  REQUIRE(eq->bands[1].gain_db == Catch::Approx(6.0));   // 2 kHz, 12 dB worse
  REQUIRE(eq->bands[2].gain_db == Catch::Approx(12.0));  // 4 kHz, 32 dB worse: capped
  REQUIRE(eq->bands[3].type == BandType::kHighShelf);    // 8 kHz
  REQUIRE(validate(*eq).ok());
  REQUIRE_FALSE(hearing_eq(std::vector<HearingPoint>{{250, -70}, {1000, -70}}).ok());
  REQUIRE_FALSE(hearing_eq(std::vector<HearingPoint>{{250, -70}, {250, -60}, {1000, -70}}).ok());
  REQUIRE_FALSE(hearing_eq(std::vector<HearingPoint>{{50, -70}, {500, -60}, {1000, -70}}).ok());
  REQUIRE_FALSE(hearing_eq(std::vector<HearingPoint>{{250, -170}, {500, -60}, {1000, -70}}).ok());
}
