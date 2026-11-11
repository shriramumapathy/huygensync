#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "huysync/dsp/output_chain.hpp"

#include "support/alloc_counter.hpp"
#include "support/sine_fetcher.hpp"

using namespace huysync;
using namespace huysync::dsp;

TEST_CASE("OutputChain render performs no allocation", "[dsp]") {
  for (auto q : {ResamplerQuality::kFast, ResamplerQuality::kBalanced, ResamplerQuality::kBest}) {
    ChainConfig cfg;
    cfg.quality = q;
    cfg.device_rate = 44100.0;
    cfg.device_bits = 16;
    OutputChain chain(cfg);
    test::SineFetcher src(440.0, 0.5F);
    std::vector<float> out(2 * 1024);
    ChainParams p;
    p.eq.bands[0] = EqBand{true, BandType::kLowShelf, 100.0F, 0.7F, 6.0F};
    p.route = RouteMode::kMono;
    p.gain = 0.5F;
    test::arm_alloc_counter();
    for (int i = 0; i < 100; ++i) {
      if (i == 50) chain.set_params(p);
      chain.set_ratio(chain.nominal_ratio() * (i % 2 == 0 ? 1.001 : 0.999));
      chain.render(out, src);
    }
    chain.reset(10.5);
    chain.render(out, src);
    const std::size_t allocs = test::disarm_alloc_counter();
    REQUIRE(allocs == 0);
  }
}
