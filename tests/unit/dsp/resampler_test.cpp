#include "huysync/dsp/resampler.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "huysync/dsp/output_chain.hpp"

#include "support/sine_fetcher.hpp"

using namespace huysync;
using namespace huysync::dsp;

namespace {

// Renders `blocks` device blocks and returns the SNR (dB) against the ideal sine evaluated at each output
// frame's own position, skipping the first block.
double snr_db(ResamplerQuality q, double ratio, double freq, int blocks = 200) {
  ChainConfig cfg;
  cfg.quality = q;
  cfg.device_rate = 48000.0 / ratio;
  OutputChain chain(cfg);
  chain.set_ratio(ratio);
  test::SineFetcher src(freq, 0.5F);
  std::vector<float> out(2 * 480);
  double sig = 0.0;
  double err = 0.0;
  for (int b = 0; b < blocks; ++b) {
    const double start = chain.position();
    chain.render(out, src);
    if (b == 0) continue;
    for (std::size_t j = 0; j < 480; ++j) {
      const double ideal = src.value(start + static_cast<double>(j) * ratio);
      const double e = static_cast<double>(out[2 * j]) - ideal;
      sig += ideal * ideal;
      err += e * e;
    }
  }
  return 10.0 * std::log10(sig / std::max(err, 1e-30));
}

}  // namespace

TEST_CASE("resampler output is the right sine for drift ratios and 48k->44.1k", "[dsp]") {
  struct Case {
    ResamplerQuality q;
    double min_snr;
  };
  for (const Case c : {Case{ResamplerQuality::kFast, 50.0}, Case{ResamplerQuality::kBalanced, 80.0},
                       Case{ResamplerQuality::kBest, 90.0}}) {
    for (double ratio : {0.995, 0.999, 1.0, 1.001, 1.005, 48000.0 / 44100.0}) {
      const double snr = snr_db(c.q, ratio, 1000.0);
      INFO(to_string(c.q) << " ratio " << ratio << " snr " << snr << " dB");
      REQUIRE(snr > c.min_snr);
    }
  }
}

TEST_CASE("resampler frame count over a long run matches the ratio", "[dsp]") {
  for (double ratio : {0.995, 1.005, 48000.0 / 44100.0}) {
    auto r = make_resampler(ResamplerQuality::kBalanced, 2, ratio, 1024);
    r->set_ratio(ratio);
    r->reset(static_cast<double>(r->lookahead()));
    std::vector<float> in(2 * 1000, 0.25F);
    std::vector<float> out(2 * 4096);
    std::size_t fed = 0;
    std::size_t produced = 0;
    for (int i = 0; i < 1000; ++i) {  // 1,000,000 input frames
      std::span<const float> rest{in};
      while (!rest.empty()) {
        const auto res = r->process(rest, out);
        fed += res.consumed;
        produced += res.produced;
        rest = rest.subspan(res.consumed * 2);
      }
    }
    // Every output frame advanced the position by exactly `ratio`.
    const double expected = (r->position() - static_cast<double>(r->lookahead())) / ratio;
    REQUIRE(std::abs(static_cast<double>(produced) - expected) < 1e-3);
    // And production keeps pace with input, within what the resampler buffers internally.
    REQUIRE(std::abs(static_cast<double>(produced) - static_cast<double>(fed) / ratio) <
            static_cast<double>(r->max_input_block() + 2 * r->lookahead() + 8) / ratio);
  }
}

TEST_CASE("ratio changes mid-stream are continuous", "[dsp]") {
  // A 200 Hz sine at amplitude 0.5 never moves more than 2*pi*f/fs*A*(max ratio) between samples. A phase
  // jump at a ratio change would show up as a larger step.
  ChainConfig cfg;
  OutputChain chain(cfg);
  test::SineFetcher src(200.0, 0.5F);
  std::vector<float> out(2 * 256);
  const double bound = 2.0 * std::numbers::pi * 200.0 / 48000.0 * 0.5 * 1.006 + 1e-4;
  float prev = 0.0F;
  bool first = true;
  double worst = 0.0;
  for (int b = 0; b < 400; ++b) {
    chain.set_ratio(b % 2 == 0 ? 1.005 : 0.995);
    chain.render(out, src);
    for (std::size_t j = 0; j < 256; ++j) {
      if (!first) worst = std::max(worst, std::abs(static_cast<double>(out[2 * j] - prev)));
      prev = out[2 * j];
      first = false;
    }
  }
  INFO("worst step " << worst << " bound " << bound);
  REQUIRE(worst < bound);
}

TEST_CASE("resampler quality names round-trip", "[dsp]") {
  REQUIRE(resampler_quality_from_string("best") == ResamplerQuality::kBest);
  REQUIRE_FALSE(resampler_quality_from_string("x").has_value());
}
