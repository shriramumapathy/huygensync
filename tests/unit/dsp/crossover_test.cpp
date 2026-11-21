#include "huysync/dsp/crossover.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

#include "huysync/dsp/eq_presets.hpp"
#include "huysync/dsp/layout.hpp"
#include "huysync/dsp/response.hpp"

using namespace huysync;
using namespace huysync::dsp;

namespace {

constexpr double kRate = 48000.0;
constexpr std::size_t kSettle = 4800;  // past the 20 ms crossfade from "off"
constexpr std::size_t kLength = 96000;

// What an impulse becomes in a crossover with these settings (left channel), once the crossover has
// settled on them.
std::vector<double> impulse_response(const CrossoverSettings& s) {
  Crossover x(kRate);
  x.set(s);
  std::vector<float> buf((kSettle + kLength) * 2, 0.0F);
  buf[kSettle * 2] = 1.0F;
  buf[kSettle * 2 + 1] = 1.0F;
  x.process(buf);
  std::vector<double> h(kLength);
  for (std::size_t i = 0; i < kLength; ++i) h[i] = buf[(kSettle + i) * 2];
  return h;
}

double gain_db(const std::vector<double>& h, double hz) {
  std::complex<double> sum{};
  const double w = 2.0 * std::numbers::pi * hz / kRate;
  for (std::size_t i = 0; i < h.size(); ++i) sum += h[i] * std::polar(1.0, -w * static_cast<double>(i));
  return 20.0 * std::log10(std::max(std::abs(sum), 1e-12));
}

// The gain of a Linkwitz-Riley filter `slope` dB per octave steep on its stop side. `above` and `below`
// are the corner and the measured frequency, the higher one first:
// 1 / (1 + (W_above / W_below)^(2n)), n the order of the Butterworth half, W the frequency as the bilinear
// transform bends it.
double expected_db(double above, double below, std::uint8_t slope) {
  const auto bent = [](double hz) { return std::tan(std::numbers::pi * hz / kRate); };
  const double n = slope == 48 ? 4.0 : 2.0;
  return -20.0 * std::log10(1.0 + std::pow(bent(above) / bent(below), 2.0 * n));
}

CrossoverSettings low(float hz, std::uint8_t slope) { return {0.0F, hz, slope}; }
CrossoverSettings high(float hz, std::uint8_t slope) { return {hz, 0.0F, slope}; }

}  // namespace

TEST_CASE("crossover_01_low_pass_plus_high_pass_sum_to_flat_magnitude", "[dsp][crossover]") {
  const auto points = log_spaced(20.0, 20000.0, 31);
  for (const std::uint8_t slope : {std::uint8_t{24}, std::uint8_t{48}}) {
    for (const float hz : {40.0F, 80.0F, 120.0F, 1000.0F, 3500.0F}) {
      const auto lp = impulse_response(low(hz, slope));
      const auto hp = impulse_response(high(hz, slope));
      std::vector<double> sum(kLength);
      for (std::size_t i = 0; i < kLength; ++i) sum[i] = lp[i] + hp[i];
      INFO("slope " << int{slope} << " at " << hz << " Hz");
      for (const double f : points) REQUIRE(std::abs(gain_db(sum, f)) < 0.1);
      // Each side is 6 dB down where they meet, and falls at its slope beyond.
      REQUIRE(std::abs(gain_db(lp, hz) + 6.02) < 0.1);
      REQUIRE(std::abs(gain_db(hp, hz) + 6.02) < 0.1);
      // Two octaves out, each side is where a Linkwitz-Riley filter of that slope is (on the frequency
      // axis as the bilinear transform bends it): about 24 or 48 dB per octave down.
      REQUIRE(std::abs(gain_db(lp, hz * 4.0) - expected_db(hz * 4.0, hz, slope)) < 0.2);
      REQUIRE(std::abs(gain_db(hp, hz / 4.0) - expected_db(hz, hz / 4.0, slope)) < 0.2);
      REQUIRE(gain_db(hp, hz / 4.0) < -1.9 * slope);
      REQUIRE(gain_db(lp, hz * 4.0) < -1.9 * slope);
    }
  }
}

TEST_CASE("crossover: off is untouched, and a change never steps", "[dsp][crossover]") {
  Crossover x(kRate);
  std::vector<float> in(2000);
  for (std::size_t i = 0; i < in.size(); ++i)
    in[i] = 0.5F * static_cast<float>(std::sin(0.01 * static_cast<double>(i)));
  auto out = in;
  x.process(out);
  REQUIRE(out == in);
  REQUIRE_FALSE(x.active());
  // A 100 Hz tone, then the high-pass at 2 kHz comes in: the tone fades away over the crossfade instead of
  // stopping at once.
  std::vector<float> tone(9600 * 2);
  for (std::size_t i = 0; i < 9600; ++i) {
    tone[2 * i] = tone[2 * i + 1] =
        0.5F * static_cast<float>(std::sin(2.0 * std::numbers::pi * 100.0 * static_cast<double>(i) / kRate));
  }
  x.set(high(2000.0F, 24));
  x.process(tone);
  const float tone_step = 0.5F * static_cast<float>(2.0 * std::numbers::pi * 100.0 / kRate);
  for (std::size_t i = 1; i < 9600; ++i) {
    REQUIRE(std::abs(tone[2 * i] - tone[2 * (i - 1)]) < tone_step + 0.5F / 960.0F + 1e-4F);
  }
  REQUIRE(std::abs(tone[2 * 9000]) < 1e-3F);
  // Turning it off again ends as bit-exact passthrough.
  x.set(CrossoverSettings{});
  std::vector<float> silence(4800 * 2, 0.0F);
  x.process(silence);
  out = in;
  x.process(out);
  REQUIRE(out == in);
}

TEST_CASE("crossover settings from outside are range-checked", "[dsp][crossover]") {
  REQUIRE(validate(CrossoverSettings{}).ok());
  REQUIRE(validate(CrossoverSettings{80.0F, 0.0F, 24}).ok());
  REQUIRE(validate(CrossoverSettings{80.0F, 4000.0F, 48}).ok());
  REQUIRE_FALSE(validate(CrossoverSettings{10.0F, 0.0F, 24}).ok());
  REQUIRE_FALSE(validate(CrossoverSettings{0.0F, 30000.0F, 24}).ok());
  REQUIRE_FALSE(validate(CrossoverSettings{80.0F, 0.0F, 12}).ok());
  REQUIRE_FALSE(validate(CrossoverSettings{500.0F, 200.0F, 24}).ok());
  REQUIRE_FALSE(validate(CrossoverSettings{std::nanf(""), 0.0F, 24}).ok());
}

TEST_CASE("layout_01_a_layout_sets_the_documented_matrix_and_crossover_for_each_role", "[dsp][layout]") {
  using R = SpeakerRole;
  REQUIRE(layout_roles(Layout::kStereo, 3, 0) == std::vector{R::kFull, R::kFull, R::kFull});
  REQUIRE(layout_roles(Layout::kParty, 2, 0) == std::vector{R::kCentre, R::kCentre});
  REQUIRE(layout_roles(Layout::kPair, 4, 0) == std::vector{R::kLeft, R::kRight, R::kLeft, R::kRight});
  REQUIRE(layout_roles(Layout::kStereoSub, 3, 1) == std::vector{R::kFull, R::kSub, R::kFull});
  REQUIRE(layout_roles(Layout::kPairSub, 3, 2) == std::vector{R::kLeft, R::kRight, R::kSub});
  REQUIRE(layout_roles(Layout::kPairSub, 3, 0) == std::vector{R::kSub, R::kLeft, R::kRight});
  REQUIRE(layout_roles(Layout::kPairSub, 3, 99) == std::vector{R::kLeft, R::kRight, R::kSub});
  REQUIRE(layout_roles(Layout::kPairSub, 0, 0).empty());

  const struct {
    R role;
    RouteMode route;
  } table[] = {{R::kFull, RouteMode::kStereo},
               {R::kLeft, RouteMode::kLeft},
               {R::kRight, RouteMode::kRight},
               {R::kCentre, RouteMode::kMono},
               {R::kSub, RouteMode::kMono}};
  for (const auto& row : table) {
    for (const bool with_sub : {false, true}) {
      const auto s = role_settings(row.role, 90.0F, with_sub);
      INFO(to_string(row.role) << (with_sub ? " with a sub" : ""));
      REQUIRE(s.mix == mix_preset(row.route));
      REQUIRE(s.crossover.slope_db == 24);
      REQUIRE(s.crossover.low_pass_hz == (row.role == R::kSub ? 90.0F : 0.0F));
      REQUIRE(s.crossover.high_pass_hz == (row.role != R::kSub && with_sub ? 90.0F : 0.0F));
      REQUIRE(validate(s.crossover).ok());
      REQUIRE(role_of(s.mix, s.crossover) == row.role);  // and it reads back as the same role
      REQUIRE(speaker_role_from_string(to_string(row.role)) == row.role);
    }
  }
  // Balance and polarity are not part of a role; anything else is no role.
  MixSettings m = mix_preset(RouteMode::kLeft);
  m.balance = 0.4F;
  m.inverted = true;
  REQUIRE(role_of(m, {}) == R::kLeft);
  m.lr = 0.3F;
  REQUIRE_FALSE(role_of(m, {}).has_value());
  REQUIRE_FALSE(role_of(mix_preset(RouteMode::kStereo), CrossoverSettings{0.0F, 100.0F, 24}).has_value());
  REQUIRE_FALSE(role_of(mix_preset(RouteMode::kMono), CrossoverSettings{40.0F, 100.0F, 24}).has_value());
  for (const char* name : {"stereo", "party", "pair", "stereo_sub", "pair_sub"}) {
    REQUIRE(to_string(*layout_from_string(name)) == name);
  }
  REQUIRE_FALSE(layout_from_string("7.1").has_value());  // 5.1 is one since P26
  REQUIRE(has_sub(Layout::kPairSub));
  REQUIRE_FALSE(has_sub(Layout::kPair));
}

TEST_CASE("every shipped equaliser preset is valid and found by its name and by its bands", "[dsp][eq]") {
  REQUIRE(eq_presets().size() >= 8);
  REQUIRE(eq_presets().front().name == "flat");
  REQUIRE(eq_presets().front().settings == EqSettings{});
  for (const auto& p : eq_presets()) {
    INFO(p.name);
    REQUIRE(validate(p.settings).ok());
    REQUIRE(find_eq_preset(p.name) == &p);
    REQUIRE(eq_preset_of(p.settings) == &p);
    REQUIRE_FALSE(p.about.empty());
  }
  REQUIRE(find_eq_preset("nope") == nullptr);
  EqSettings other;
  other.bands[0] = {true, BandType::kPeaking, 432.0F, 3.0F, 1.5F};
  REQUIRE(eq_preset_of(other) == nullptr);
}

TEST_CASE("surround_01_surround_layouts_place_fronts_centre_rears_and_a_sub", "[dsp][layout][surround]") {
  using R = SpeakerRole;
  REQUIRE(layout_roles(Layout::k30, 3, 0) == std::vector<R>{R::kFrontLeft, R::kFrontRight, R::kFrontCentre});
  REQUIRE(layout_roles(Layout::k51, 6, 5) == std::vector<R>{R::kFrontLeft, R::kFrontRight, R::kFrontCentre,
                                                            R::kRearLeft, R::kRearRight, R::kSub});
  // A seventh output in 5.0 is another rear left; a fourth in 3.0 another front left.
  REQUIRE(layout_roles(Layout::k50, 6, 0).back() == R::kRearLeft);
  REQUIRE(layout_roles(Layout::k30, 4, 0).back() == R::kFrontLeft);
  REQUIRE(min_outputs(Layout::k51) == 6);
  REQUIRE(min_outputs(Layout::kPair) == 0);
  REQUIRE(has_sub(Layout::k31));
  // Each role reads back from what it sets, upmix included; a sub stays a sub.
  for (const auto name : role_names()) {
    const auto role = *speaker_role_from_string(name);
    const auto s = role_settings(role, 100.0F, false);
    INFO(name);
    REQUIRE(role_of(s.mix, s.crossover, s.upmix) == role);
  }
  const auto rear = role_settings(R::kRearRight, 100.0F, true);
  REQUIRE(rear.upmix.part == UpmixPart::kRear);
  REQUIRE(rear.crossover.high_pass_hz == 100.0F);
  REQUIRE(role_of(rear.mix, rear.crossover, rear.upmix) == R::kRearRight);
  // The same matrix without the upmix is the plain role, and 5.1 is recognised as a layout.
  REQUIRE(role_of(rear.mix, {}, {}) == R::kRight);
  std::vector<std::optional<R>> five{R::kFrontLeft, R::kFrontRight, R::kFrontCentre,
                                     R::kRearLeft,  R::kRearRight,  R::kSub};
  REQUIRE(layout_of(five) == Layout::k51);
}
