#include "huysync/dsp/loudness.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

using namespace huysync;
using namespace huysync::dsp;

namespace {

constexpr double kRate = 48000.0;

std::vector<float> sine(double amp_l, double amp_r, double seconds) {
  const auto n = static_cast<std::size_t>(seconds * kRate);
  std::vector<float> v(n * 2);
  for (std::size_t i = 0; i < n; ++i) {
    const double s = std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(i) / kRate);
    v[2 * i] = static_cast<float>(amp_l * s);
    v[2 * i + 1] = static_cast<float>(amp_r * s);
  }
  return v;
}

// A stand-in for a music track: noise whose level swells and falls (0.4 Hz), at `gain`.
std::vector<float> track(double gain, double seconds, std::uint32_t seed) {
  std::mt19937 rng(seed);
  std::normal_distribution<double> noise(0.0, 0.1);
  const auto n = static_cast<std::size_t>(seconds * kRate);
  std::vector<float> v(n * 2);
  for (std::size_t i = 0; i < n; ++i) {
    const double swell = 0.6 + 0.4 * std::sin(2.0 * std::numbers::pi * 0.4 * static_cast<double>(i) / kRate);
    v[2 * i] = static_cast<float>(gain * swell * noise(rng));
    v[2 * i + 1] = static_cast<float>(gain * swell * noise(rng));
  }
  return v;
}

std::span<const float> last(const std::vector<float>& v, double seconds) {
  const auto n = static_cast<std::size_t>(seconds * kRate) * 2;
  return std::span<const float>(v).subspan(v.size() - n);
}

void run(LoudnessNormalizer& n, std::vector<float>& v) {
  for (std::size_t i = 0; i < v.size(); i += 2048) {
    n.process(std::span<float>(v).subspan(i, std::min<std::size_t>(2048, v.size() - i)));
  }
}

}  // namespace

TEST_CASE("BS.1770: a full-scale 1 kHz sine reads -3.01 LUFS in one channel and 0 LUFS in both",
          "[dsp][loudness]") {
  REQUIRE(std::abs(integrated_loudness(sine(1.0, 0.0, 5.0)) - (-3.01)) < 0.1);
  REQUIRE(std::abs(integrated_loudness(sine(1.0, 1.0, 5.0)) - 0.0) < 0.1);
  REQUIRE(std::abs(integrated_loudness(sine(0.1, 0.1, 5.0)) - (-20.0)) < 0.1);
  REQUIRE(std::isinf(integrated_loudness(sine(0.0, 0.0, 5.0))));
}

TEST_CASE("two tracks 20 LU apart end within 1 LU of each other and of the target", "[dsp][loudness]") {
  const auto quiet = track(0.25, 30.0, 1);
  const auto loud = track(2.5, 30.0, 2);  // 20 dB louder; peaks over full scale are the limiter's job
  INFO("tracks: " << integrated_loudness(quiet) << " and " << integrated_loudness(loud) << " LUFS");
  REQUIRE(integrated_loudness(loud) - integrated_loudness(quiet) > 19.0);
  LoudnessNormalizer n;
  n.set({true, -18.0F});
  auto a = quiet;
  auto b = loud;
  run(n, a);
  const double a_out = integrated_loudness(last(a, 15.0));
  run(n, b);
  const double b_out = integrated_loudness(last(b, 15.0));
  INFO("out: " << a_out << " and " << b_out << " LUFS, gain now " << n.gain_db() << " dB");
  REQUIRE(std::abs(a_out - b_out) <= 1.0);
  REQUIRE(std::abs(a_out - (-18.0)) <= 1.0);
  REQUIRE(std::abs(b_out - (-18.0)) <= 1.0);
}

TEST_CASE("silence does not move the normaliser; a much quieter track is followed; disabled is bit-exact",
          "[dsp][loudness]") {
  LoudnessNormalizer n;
  auto v = track(0.5, 1.0, 3);
  const auto before = v;
  run(n, v);
  REQUIRE(v == before);  // disabled by default

  n.set({true, -18.0F});
  auto music = track(1.0, 20.0, 4);
  run(n, music);
  const double settled = n.estimate_lufs();
  auto pause = sine(0.0, 0.0, 1.0);
  run(n, pause);  // the first moments of a pause still hold the music's last notes
  REQUIRE(std::abs(n.estimate_lufs() - settled) < 0.5);
  const double held = n.estimate_lufs();
  pause = sine(0.0, 0.0, 10.0);
  run(n, pause);
  REQUIRE(n.estimate_lufs() == held);
  // A track 15 LU quieter than the last one (within what the gain may add) still ends at the target.
  auto quiet = track(0.18, 30.0, 5);
  run(n, quiet);
  INFO("quiet track " << integrated_loudness(track(0.18, 30.0, 5)) << " LUFS, out "
                      << integrated_loudness(last(quiet, 10.0)));
  REQUIRE(std::abs(integrated_loudness(last(quiet, 10.0)) - (-18.0)) <= 1.0);
}

TEST_CASE("the normaliser's gain stays within its limits and loudness settings are validated",
          "[dsp][loudness]") {
  LoudnessNormalizer n;
  n.set({true, -18.0F});
  auto faint = track(0.02, 30.0, 6);  // about 22 dB under the target: more than the gain may add
  run(n, faint);
  REQUIRE(n.gain_db() == LoudnessNormalizer::kMaxGainDb);
  REQUIRE(validate(LoudnessSettings{true, -23.0F}));
  REQUIRE_FALSE(validate(LoudnessSettings{true, -50.0F}));
  REQUIRE_FALSE(validate(LoudnessSettings{true, NAN}));
}
