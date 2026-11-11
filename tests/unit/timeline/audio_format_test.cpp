#include "huysync/timeline/audio_format.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

using namespace huysync;
using namespace huysync::timeline;
using Catch::Matchers::WithinAbs;

TEST_CASE("integer formats round-trip exactly through float", "[timeline]") {
  for (auto fmt : {SampleFormat::kS16, SampleFormat::kS24, SampleFormat::kS24In32, SampleFormat::kS32}) {
    const std::size_t bps = bytes_per_sample(fmt);
    std::vector<std::byte> in(bps * 5);
    // Values: 0, +1 LSB, -1 LSB, max, min.
    std::vector<float> f(5);
    const int bits = bit_depth(fmt);
    const double scale = std::ldexp(1.0, bits - 1);
    const std::array<double, 5> vals{0.0, 1.0, -1.0, scale - 1.0, -scale};
    for (std::size_t i = 0; i < 5; ++i) f[i] = static_cast<float>(vals[i] / scale);
    if (bits < 32) {  // float32 can represent every value of 24-bit and 16-bit exactly
      REQUIRE(from_float(f, fmt, in) == 5);
      std::vector<float> back(5);
      REQUIRE(to_float(in, fmt, back) == 5);
      for (std::size_t i = 0; i < 5; ++i) REQUIRE(back[i] == f[i]);
    }
  }
}

TEST_CASE("from_float clips instead of wrapping", "[timeline]") {
  std::array<float, 4> f{2.0F, -2.0F, 1.0F, NAN};
  std::array<std::byte, 8> out{};
  REQUIRE(from_float(f, SampleFormat::kS16, out) == 4);
  std::array<float, 4> back{};
  REQUIRE(to_float(out, SampleFormat::kS16, back) == 4);
  REQUIRE_THAT(back[0], WithinAbs(32767.0 / 32768.0, 1e-9));
  REQUIRE(back[1] == -1.0F);
  REQUIRE_THAT(back[2], WithinAbs(32767.0 / 32768.0, 1e-9));
  REQUIRE(back[3] == 0.0F);
}

TEST_CASE("s24 packed reads sign-extended little-endian", "[timeline]") {
  const std::array<std::byte, 3> neg_one{std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF}};
  std::array<float, 1> out{};
  REQUIRE(to_float(neg_one, SampleFormat::kS24, out) == 1);
  REQUIRE(out[0] == -1.0F / 8388608.0F);
}

TEST_CASE("partial samples are not converted", "[timeline]") {
  std::array<std::byte, 5> in{};
  std::array<float, 4> out{};
  REQUIRE(to_float(in, SampleFormat::kS16, out) == 2);
}

TEST_CASE("to_stereo duplicates mono and drops extra channels", "[timeline]") {
  const std::array<float, 2> mono{0.25F, 0.5F};
  std::array<float, 4> out{};
  REQUIRE(to_stereo(mono, 1, out) == 2);
  REQUIRE(out == std::array<float, 4>{0.25F, 0.25F, 0.5F, 0.5F});
  const std::array<float, 3> three{1.0F, 2.0F, 3.0F};
  std::array<float, 2> out2{};
  REQUIRE(to_stereo(three, 3, out2) == 1);
  REQUIRE(out2 == std::array<float, 2>{1.0F, 2.0F});
}

TEST_CASE("validate rejects nonsense formats", "[timeline]") {
  REQUIRE(validate(AudioFormat{}).ok());
  REQUIRE_FALSE(validate(AudioFormat{SampleRate{0}, 2, SampleFormat::kS16}).ok());
  REQUIRE_FALSE(validate(AudioFormat{kInternalRate, 0, SampleFormat::kS16}).ok());
  REQUIRE_FALSE(validate(AudioFormat{kInternalRate, 99, SampleFormat::kS16}).ok());
  REQUIRE(sample_format_from_string("s24_32") == SampleFormat::kS24In32);
  REQUIRE_FALSE(sample_format_from_string("bogus").has_value());
}
