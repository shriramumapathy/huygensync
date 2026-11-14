#include "huysync/api/spectrum.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace huysync;
using api::kSpectrumBands;
using api::SpectrumAnalyzer;

namespace {
dsp::ScopeBlock sine(double freq, float amp) {
  dsp::ScopeBlock b;
  for (std::size_t i = 0; i < dsp::kScopeFrames; ++i) {
    b.mono[i] =
        amp * static_cast<float>(std::sin(2.0 * std::numbers::pi * freq * static_cast<double>(i) / 48000.0));
  }
  return b;
}

std::size_t loudest(const std::array<float, kSpectrumBands>& s) {
  return static_cast<std::size_t>(std::max_element(s.begin(), s.end()) - s.begin());
}
}  // namespace

TEST_CASE("spectrum bands run from 40 Hz to 16 kHz in equal ratios", "[api][spectrum]") {
  SpectrumAnalyzer a;
  const auto& c = a.centres();
  REQUIRE(c.front() > 40.0);
  REQUIRE(c.back() < 16000.0);
  for (std::size_t b = 1; b < kSpectrumBands; ++b) {
    REQUIRE(std::abs(c[b] / c[b - 1] - std::pow(400.0, 1.0 / 24.0)) < 1e-9);
  }
}

TEST_CASE("a full-scale sine reads 0 dB in its band and little elsewhere", "[api][spectrum]") {
  SpectrumAnalyzer a;
  for (const double freq : {900.0, 5000.0}) {
    const auto s = a.analyze(sine(freq, 1.0F));
    const std::size_t top = loudest(s);
    const auto& c = a.centres();
    const double half_band = std::pow(400.0, 0.5 / 24.0);
    REQUIRE(freq > c[top] / half_band);
    REQUIRE(freq < c[top] * half_band);
    REQUIRE(std::abs(s[top]) < 0.5F);
    for (std::size_t b = 0; b < kSpectrumBands; ++b) {
      if (b + 3 < top || b > top + 3) REQUIRE(s[b] < -60.0F);
    }
  }
  // Low down the bands are narrower than the window resolves: the tone spreads over its neighbours.
  const auto low = a.analyze(sine(100.0, 1.0F));
  REQUIRE(std::abs(a.centres()[loudest(low)] - 100.0) < 15.0);
  REQUIRE(low[loudest(low)] > -3.0F);
  REQUIRE(low[loudest(low)] <= 0.0F);
  REQUIRE(low[12] < -60.0F);
  // Half the amplitude is 6 dB less.
  const auto half = a.analyze(sine(900.0, 0.5F));
  REQUIRE(std::abs(half[loudest(half)] + 6.02F) < 0.5F);
}

TEST_CASE("silence reads the floor in every band", "[api][spectrum]") {
  SpectrumAnalyzer a;
  for (float v : a.analyze(dsp::ScopeBlock{})) REQUIRE(v == api::kSpectrumFloorDb);
}
