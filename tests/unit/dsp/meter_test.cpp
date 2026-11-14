#include "huysync/dsp/meter.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "huysync/dsp/output_chain.hpp"

#include "support/sine_fetcher.hpp"

using namespace huysync;
using namespace huysync::dsp;

namespace {
// `seconds` of a sine, left at `amp_l` and right at `amp_r`, fed in 10 ms blocks.
void feed(Meter& m, double seconds, float amp_l, float amp_r, double freq = 997.0) {
  std::vector<float> block(2 * 480);
  const auto blocks = static_cast<std::size_t>(seconds * 100.0);
  std::size_t n = 0;
  for (std::size_t b = 0; b < blocks; ++b) {
    for (std::size_t i = 0; i < 480; ++i, ++n) {
      const auto v =
          static_cast<float>(std::sin(2.0 * std::numbers::pi * freq * static_cast<double>(n) / 48000.0));
      block[2 * i] = amp_l * v;
      block[2 * i + 1] = amp_r * v;
    }
    m.process(block, 1.0F);
  }
}
}  // namespace

TEST_CASE("meters read a known sine within 0.1 dB", "[dsp][meter]") {
  Meter m(48000.0);
  feed(m, 3.0, 0.5F, 0.125F);
  const auto& r = m.reading();
  REQUIRE(std::abs(to_dbfs(r.peak[0]) - (-6.0206F)) < 0.1F);
  REQUIRE(std::abs(to_dbfs(r.peak[1]) - (-18.0618F)) < 0.1F);
  REQUIRE(std::abs(to_dbfs(r.rms[0]) - (-9.0309F)) < 0.1F);  // peak - 3.01 dB
  REQUIRE(std::abs(to_dbfs(r.rms[1]) - (-21.0721F)) < 0.1F);
  REQUIRE(r.limiter_gain == 1.0F);
}

TEST_CASE("the peak falls 20 dB in 1.7 s and the RMS follows within a second", "[dsp][meter]") {
  Meter m(48000.0);
  feed(m, 2.0, 1.0F, 1.0F);
  const float before = to_dbfs(m.reading().peak[0]);
  feed(m, 1.7, 0.0F, 0.0F);
  REQUIRE(std::abs(to_dbfs(m.reading().peak[0]) - (before - 20.0F)) < 0.2F);
  REQUIRE(to_dbfs(m.reading().rms[0]) < -20.0F);
  feed(m, 20.0, 0.0F, 0.0F);
  REQUIRE(to_dbfs(m.reading().peak[0]) == -120.0F);  // silence is the floor, not -inf
  REQUIRE(to_dbfs(0.0F) == -120.0F);
  REQUIRE(to_dbfs(1.0F) == 0.0F);
}

TEST_CASE("limiter reduction shows at once and recovers", "[dsp][meter]") {
  Meter m(48000.0);
  std::vector<float> block(2 * 480, 0.1F);
  m.process(block, 0.5F);
  REQUIRE(m.reading().limiter_gain == 0.5F);
  m.process(block, 1.0F);
  REQUIRE(m.reading().limiter_gain > 0.5F);
  REQUIRE(m.reading().limiter_gain < 0.6F);
  for (int i = 0; i < 1000; ++i) m.process(block, 1.0F);
  REQUIRE(m.reading().limiter_gain > 0.999F);
}

TEST_CASE("the scope holds the latest frames, oldest first", "[dsp][meter]") {
  Meter m(48000.0);
  std::vector<float> block(2 * 500);
  float n = 0.0F;
  for (int b = 0; b < 9; ++b) {  // 4500 frames: wraps the 2048-frame ring twice
    for (std::size_t i = 0; i < 500; ++i, n += 1.0F) {
      block[2 * i] = n;
      block[2 * i + 1] = n + 2.0F;  // mono = n + 1
    }
    m.process(block, 1.0F);
  }
  ScopeBlock s;
  m.scope(s);
  for (std::size_t i = 0; i < kScopeFrames; ++i) {
    REQUIRE(s.mono[i] == static_cast<float>(4500 - kScopeFrames + i) + 1.0F);
  }
}

TEST_CASE("the chain meters what leaves the limiter", "[dsp][meter]") {
  OutputChain chain(ChainConfig{});
  test::SineFetcher src(997.0, 0.5F);
  std::vector<float> block(2 * 480);
  ChainParams p;
  p.gain = 0.5F;
  chain.set_params(p);
  for (int i = 0; i < 300; ++i) chain.render(block, src);
  REQUIRE(std::abs(to_dbfs(chain.meter().reading().peak[0]) - (-12.0412F)) < 0.1F);
  REQUIRE(chain.meter().reading().limiter_gain == 1.0F);
  // Twice full scale into the limiter: it turns the signal down and the meter says by how much.
  test::SineFetcher loud(997.0, 1.0F);
  p.gain = 2.0F;
  chain.set_params(p);
  for (int i = 0; i < 300; ++i) chain.render(block, loud);
  REQUIRE(chain.meter().reading().limiter_gain < 0.6F);
  REQUIRE(chain.meter().reading().peak[0] <= 1.0F);
}
