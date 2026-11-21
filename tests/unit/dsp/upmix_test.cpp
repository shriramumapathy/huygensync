#include "huysync/dsp/upmix.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

using namespace huysync::dsp;

namespace {

constexpr double kRate = 48000.0;

std::vector<float> stereo(std::size_t frames, auto left, auto right) {
  std::vector<float> s(frames * 2);
  for (std::size_t i = 0; i < frames; ++i) {
    s[2 * i] = left(i);
    s[2 * i + 1] = right(i);
  }
  return s;
}

float sine(std::size_t i) {
  return 0.5F * static_cast<float>(std::sin(2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / kRate));
}

double rms(const std::vector<float>& s, int ch, std::size_t from) {
  double e = 0;
  std::size_t n = 0;
  for (std::size_t i = from; 2 * i + 1 < s.size(); ++i, ++n)
    e += s[2 * i + static_cast<std::size_t>(ch)] * s[2 * i + static_cast<std::size_t>(ch)];
  return std::sqrt(e / static_cast<double>(n));
}

std::vector<float> run(UpmixPart part, std::vector<float> s) {
  Upmix u(kRate);
  u.set({part});
  // Settle the fade and the correlation first on the same signal, as music would have.
  auto warm = s;
  u.process(warm);
  u.process(s);
  return s;
}

}  // namespace

TEST_CASE("upmix_01_none_passes_the_samples_bit_exact", "[dsp][upmix]") {
  Upmix u(kRate);
  auto s = stereo(4800, sine, [](std::size_t i) { return -sine(i + 7); });
  const auto before = s;
  u.process(s);
  REQUIRE(s == before);
}

TEST_CASE("upmix_02_mono_goes_to_the_centre_and_nowhere_else", "[dsp][upmix]") {
  const auto mono = stereo(9600, sine, sine);
  const double in = rms(mono, 0, 0);
  REQUIRE(std::abs(rms(run(UpmixPart::kCentre, mono), 0, 0) - in) < 0.01 * in);
  REQUIRE(rms(run(UpmixPart::kFront, mono), 0, 0) < 0.01 * in);  // a voice is not heard three times
  REQUIRE(rms(run(UpmixPart::kRear, mono), 1, 0) < 0.01 * in);   // nor from behind
}

TEST_CASE("upmix_03_unrelated_sides_leave_the_centre_nearly_silent", "[dsp][upmix]") {
  std::mt19937 rng(3);
  std::normal_distribution<float> n(0.0F, 0.2F);
  std::vector<float> a(48000);
  std::vector<float> b(48000);
  for (auto& x : a) x = n(rng);
  for (auto& x : b) x = n(rng);
  const auto wide = stereo(48000, [&](std::size_t i) { return a[i]; }, [&](std::size_t i) { return b[i]; });
  const double in = rms(wide, 0, 0);
  REQUIRE(rms(run(UpmixPart::kCentre, wide), 0, 0) < 0.15 * in);
  REQUIRE(std::abs(rms(run(UpmixPart::kFront, wide), 0, 0) - in) < 0.1 * in);  // the fronts keep them
}

TEST_CASE("upmix_04_the_rears_play_the_ambience_late_and_different_on_each_side", "[dsp][upmix]") {
  // Pure side (L = -R) from silence: nothing for 12 ms, then the rears play it.
  auto side = stereo(
      24000, [](std::size_t i) { return i < 4800 ? 0.0F : sine(i); },
      [](std::size_t i) { return i < 4800 ? 0.0F : -sine(i); });
  Upmix u(kRate);
  u.set({UpmixPart::kRear});
  u.process(side);
  double early = 0;
  for (std::size_t i = 4800; i < 4800 + 500; ++i)
    early = std::max(early, static_cast<double>(std::abs(side[2 * i])));
  REQUIRE(early < 1e-3);  // 10 ms after it starts: still the 12 ms delay
  REQUIRE(rms(side, 0, 8000) > 0.1);
  // Left and right rears are not one signal: their correlation is well short of 1 either way.
  std::mt19937 rng(5);
  std::normal_distribution<float> n(0.0F, 0.2F);
  std::vector<float> a(48000);
  for (auto& x : a) x = n(rng);
  const auto noisy =
      run(UpmixPart::kRear,
          stereo(48000, [&](std::size_t i) { return a[i]; }, [&](std::size_t i) { return -a[i]; }));
  double lr = 0, ll = 0, rr = 0;
  for (std::size_t i = 4800; 2 * i + 1 < noisy.size(); ++i) {
    lr += noisy[2 * i] * noisy[2 * i + 1];
    ll += noisy[2 * i] * noisy[2 * i];
    rr += noisy[2 * i + 1] * noisy[2 * i + 1];
  }
  REQUIRE(std::abs(lr / std::sqrt(ll * rr)) < 0.5);
}

TEST_CASE("upmix_05_changing_part_crossfades_without_a_jump", "[dsp][upmix]") {
  Upmix u(kRate);
  auto s = stereo(9600, sine, sine);
  u.set({UpmixPart::kCentre});
  u.process(s);
  auto t = stereo(
      4800, [](std::size_t i) { return sine(i + 9600); }, [](std::size_t i) { return sine(i + 9600); });
  u.set({UpmixPart::kFront});  // centre to front: the mono fades out over 20 ms
  u.process(t);
  float jump = 0;
  for (std::size_t i = 1; 2 * i < t.size(); ++i) jump = std::max(jump, std::abs(t[2 * i] - t[2 * i - 2]));
  REQUIRE(jump < 0.05F);                   // a 440 Hz sine at 0.5 moves at most 0.03 a sample
  REQUIRE(std::abs(t[2 * 1199]) < 1e-3F);  // done after 20 ms (960 frames)
}
