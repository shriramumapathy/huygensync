#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "samplerate/samplerate_resampler.hpp"

using namespace huysync;

TEST_CASE("libsamplerate adapter converts 48k to 44.1k at the right frequency", "[dsp]") {
  const double ratio = 48000.0 / 44100.0;
  auto r = backends::samplerate::make_samplerate_resampler(dsp::ResamplerQuality::kBalanced, 2, 1024);
  r->set_ratio(ratio);
  r->reset(0.0);
  std::vector<float> in(2 * 1024);
  std::vector<float> out(2 * 2048);
  std::vector<float> mono;
  std::int64_t idx = 0;
  for (int b = 0; b < 200; ++b) {
    for (std::size_t i = 0; i < 1024; ++i, ++idx) {
      const auto v = static_cast<float>(
          0.5 * std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(idx) / 48000.0));
      in[2 * i] = v;
      in[2 * i + 1] = v;
    }
    std::span<const float> rest{in};
    while (!rest.empty()) {
      const auto res = r->process(rest, out);
      for (std::size_t j = 0; j < res.produced; ++j) mono.push_back(out[2 * j]);
      rest = rest.subspan(res.consumed * 2);
      if (res.consumed == 0 && res.produced == 0) break;
    }
  }
  // Count rising zero crossings over the steady part: frequency in output samples must be 1000/44100.
  int crossings = 0;
  const std::size_t from = 4410;
  for (std::size_t i = from + 1; i < mono.size(); ++i) {
    if (mono[i - 1] < 0.0F && mono[i] >= 0.0F) ++crossings;
  }
  const double seconds = static_cast<double>(mono.size() - from) / 44100.0;
  REQUIRE(std::abs(crossings / seconds - 1000.0) < 1.0);
  REQUIRE(std::abs(r->position() - static_cast<double>(mono.size()) * ratio) < 1e-6 * r->position());
}
