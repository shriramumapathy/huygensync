#include "huysync/dsp/mix_matrix.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <vector>

#include "huysync/dsp/output_chain.hpp"

#include "support/sine_fetcher.hpp"

using namespace huysync;
using namespace huysync::dsp;

namespace {
// Left and right carry different signals, so a swapped or missing coefficient shows.
std::vector<float> two_tones(std::size_t frames) {
  std::vector<float> s(frames * 2);
  for (std::size_t i = 0; i < frames; ++i) {
    s[2 * i] = 0.6F * static_cast<float>(std::sin(0.05 * static_cast<double>(i)));
    s[2 * i + 1] = 0.4F * static_cast<float>(std::cos(0.13 * static_cast<double>(i)));
  }
  return s;
}

MixSettings matrix(float ll, float lr, float rl, float rr) {
  MixSettings m;
  m.ll = ll;
  m.lr = lr;
  m.rl = rl;
  m.rr = rr;
  return m;
}
}  // namespace

TEST_CASE("matrix output is the expected sum, sample for sample", "[dsp][mixer]") {
  const auto in = two_tones(1000);
  for (const MixSettings& m : {matrix(0.25F, -0.5F, 1.0F, 0.125F), mix_preset(RouteMode::kMono),
                               mix_preset(RouteMode::kLeft), mix_preset(RouteMode::kRight)}) {
    MixMatrix mm(48000.0, 0.0);  // no ramp
    mm.set(m);
    auto out = in;
    mm.process(out);
    for (std::size_t i = 0; i < 1000; ++i) {
      REQUIRE(out[2 * i] == m.ll * in[2 * i] + m.lr * in[2 * i + 1]);
      REQUIRE(out[2 * i + 1] == m.rl * in[2 * i] + m.rr * in[2 * i + 1]);
    }
  }
}

TEST_CASE("the identity matrix passes samples bit-exact, also after a change and back", "[dsp][mixer]") {
  const auto in = two_tones(3000);
  MixMatrix mm;
  auto out = in;
  mm.process(out);
  REQUIRE(out == in);
  mm.set(mix_preset(RouteMode::kMono));
  mm.process(out);
  mm.set(MixSettings{});
  out = in;
  mm.process(out);  // 960 frames of ramp, then identity again
  REQUIRE_FALSE(mm.ramping());
  for (std::size_t i = 2 * 960; i < out.size(); ++i) REQUIRE(out[i] == in[i]);
}

TEST_CASE("a matrix change ramps: no step larger than the ramp allows", "[dsp][mixer]") {
  MixMatrix mm;
  std::vector<float> s(2 * 2000);
  for (std::size_t i = 0; i < 2000; ++i) {
    s[2 * i] = 1.0F;
    s[2 * i + 1] = -1.0F;
  }
  mm.set(mix_preset(RouteMode::kRight));  // the left side goes from +1 to -1: a swing of 2
  mm.process(s);
  double worst = 0.0;
  for (std::size_t i = 2; i < s.size(); i += 2) {
    worst = std::max(worst, std::abs(static_cast<double>(s[i] - s[i - 2])));
  }
  REQUIRE(worst <= 2.0 / 960.0 + 1e-6);  // spread over 20 ms
  REQUIRE(s[0] > 0.99F);
  REQUIRE(s[2 * 1999] == -1.0F);
  REQUIRE(s[2 * 1999 + 1] == -1.0F);
}

TEST_CASE("balance turns one side down and polarity flips the sign", "[dsp][mixer]") {
  MixSettings m;
  m.balance = -0.5F;  // towards the left: the right side at half
  REQUIRE(effective_coefficients(m) == std::array<float, 4>{1.0F, 0.0F, 0.0F, 0.5F});
  m.balance = 1.0F;  // right only
  REQUIRE(effective_coefficients(m) == std::array<float, 4>{0.0F, 0.0F, 0.0F, 1.0F});
  m.balance = 0.0F;
  m.inverted = true;
  MixMatrix mm(48000.0, 0.0);
  mm.set(m);
  const auto in = two_tones(100);
  auto out = in;
  mm.process(out);
  for (std::size_t i = 0; i < out.size(); ++i) REQUIRE(out[i] == -in[i]);
}

TEST_CASE("presets have names; any other matrix has none", "[dsp][mixer]") {
  for (auto r : {RouteMode::kStereo, RouteMode::kLeft, RouteMode::kRight, RouteMode::kMono}) {
    REQUIRE(route_of(mix_preset(r)) == r);
  }
  MixSettings m = mix_preset(RouteMode::kMono);
  m.balance = 0.3F;
  m.inverted = true;
  REQUIRE(route_of(m) == RouteMode::kMono);  // balance and polarity do not change the name
  REQUIRE_FALSE(route_of(matrix(1.0F, 0.0F, 0.0F, 0.9F)).has_value());
}

TEST_CASE("finding_05_matrix_and_balance_are_range_checked", "[dsp][mixer][regression]") {
  REQUIRE(validate(MixSettings{}));
  REQUIRE(validate(matrix(-1.0F, 1.0F, -1.0F, 1.0F)));
  REQUIRE_FALSE(validate(matrix(1.01F, 0.0F, 0.0F, 1.0F)));
  REQUIRE_FALSE(validate(matrix(1.0F, 0.0F, std::numeric_limits<float>::quiet_NaN(), 1.0F)));
  MixSettings m;
  m.balance = 1.5F;
  REQUIRE_FALSE(validate(m));
  // The real-time side ignores what validation would have refused instead of playing it.
  MixMatrix mm(48000.0, 0.0);
  mm.set(matrix(std::numeric_limits<float>::infinity(), 0.0F, 0.0F, 1.0F));
  std::vector<float> s{0.5F, 0.25F};
  mm.process(s);
  REQUIRE(s == std::vector<float>{0.5F, 0.25F});
}

TEST_CASE("solo: an output that is not soloed is silent while another is", "[dsp][mixer]") {
  ChainParams p;
  REQUIRE_FALSE(p.silent());
  p.solo_active = true;
  REQUIRE(p.silent());
  p.solo = true;
  REQUIRE_FALSE(p.silent());
  p.muted = true;  // mute wins over solo
  REQUIRE(p.silent());

  OutputChain chain(ChainConfig{});
  test::SineFetcher src(997.0, 0.5F);
  std::vector<float> block(2 * 480);
  ChainParams q;
  q.solo_active = true;
  chain.set_params(q);
  for (int i = 0; i < 20; ++i) chain.render(block, src);
  for (float v : block) REQUIRE(v == 0.0F);
}
