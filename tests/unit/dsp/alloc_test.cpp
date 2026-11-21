#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <vector>

#include "huysync/dsp/output_chain.hpp"
#include "huysync/dsp/voice.hpp"

#include "support/alloc_counter.hpp"
#include "support/sine_fetcher.hpp"

using namespace huysync;
using namespace huysync::dsp;

TEST_CASE("the allocation counter really counts", "[dsp]") {
  // Without this, a broken counter would make every "no allocation" test pass vacuously.
  test::arm_alloc_counter();
  auto p = std::make_unique<std::vector<int>>(100, 1);
  const std::size_t n = test::disarm_alloc_counter();
  REQUIRE(p->size() == 100);
  REQUIRE(n >= 1);  // optimisers may merge or elide some of the two allocations, never all of them
}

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
    p.mix = mix_preset(RouteMode::kMono);
    p.gain = 0.5F;
    p.crossover = CrossoverSettings{80.0F, 8000.0F, 48};
    p.group_eq.bands[3] = EqBand{true, BandType::kPeaking, 1000.0F, 2.0F, -3.0F};
    p.compressor = night_mode();  // P5: the compressor in the chain allocates nothing either
    p.hearing.bands[0] = EqBand{true, BandType::kHighShelf, 6000.0F, 0.7F, 9.0F};  // P17
    ChainParams bypassed = p;
    bypassed.eq_bypass = true;
    bypassed.group_eq_bypass = true;
    test::arm_alloc_counter();
    for (int i = 0; i < 100; ++i) {
      if (i == 50) chain.set_params(p);
      if (i == 70) chain.set_params(bypassed);
      chain.set_ratio(chain.nominal_ratio() * (i % 2 == 0 ? 1.001 : 0.999));
      chain.render(out, src);
    }
    chain.reset(10.5);
    chain.render(out, src);
    const std::size_t allocs = test::disarm_alloc_counter();
    REQUIRE(allocs == 0);
  }
}

TEST_CASE("VoiceProcessor allocates nothing while it plays", "[dsp][voice]") {
  VoiceProcessor v(48000.0, 512);
  std::vector<float> block(2 * 512, 0.25F);
  test::arm_alloc_counter();
  for (int i = 0; i < 50; ++i) {
    if (i == 10) v.set(VoiceSettings{true, 0.8, false});
    if (i == 30) v.set(VoiceSettings{true, 0.3, true});
    v.process(block);
  }
  REQUIRE(test::disarm_alloc_counter() == 0);
}
