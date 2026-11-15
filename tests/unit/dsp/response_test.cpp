#include "huysync/dsp/response.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

using namespace huysync;
using namespace huysync::dsp;

namespace {

constexpr double kRate = 48000.0;
constexpr std::size_t kSettle = 9600;
constexpr std::size_t kLength = 96000;

// Silence, then one impulse on both channels.
class ImpulseFetcher final : public InputFetcher {
 public:
  void fetch(std::span<float> dst) noexcept override {
    for (std::size_t i = 0; i < dst.size() / 2; ++i, ++frame_) {
      dst[2 * i] = dst[2 * i + 1] = frame_ == kSettle ? 0.05F : 0.0F;
    }
  }

 private:
  std::size_t frame_ = 0;
};

// What a whole chain with these parameters plays for that input (left channel).
std::vector<double> played(const ChainParams& p) {
  OutputChain chain(ChainConfig{});
  chain.set_params(p);
  ImpulseFetcher in;
  std::vector<float> out((kSettle + kLength) * 2);
  for (std::size_t done = 0; done < out.size(); done += 960) {
    chain.render(std::span<float>(out).subspan(done, 960), in);
  }
  std::vector<double> h(out.size() / 2);
  for (std::size_t i = 0; i < h.size(); ++i) h[i] = out[2 * i];
  return h;
}

double level_db(const std::vector<double>& h, double hz) {
  std::complex<double> sum{};
  const double w = 2.0 * std::numbers::pi * hz / kRate;
  for (std::size_t i = 0; i < h.size(); ++i) sum += h[i] * std::polar(1.0, -w * static_cast<double>(i));
  return 20.0 * std::log10(std::max(std::abs(sum), 1e-15));
}

ChainParams shaped() {
  ChainParams p;
  p.crossover = {80.0F, 0.0F, 24};
  p.eq.bands[0] = {true, BandType::kLowShelf, 150.0F, 0.707F, 5.0F};
  p.eq.bands[1] = {true, BandType::kPeaking, 1000.0F, 2.0F, 6.0F};
  p.eq.bands[3] = {true, BandType::kPeaking, 4000.0F, 4.0F, -9.0F};
  p.group_eq.bands[0] = {true, BandType::kHighShelf, 6000.0F, 0.707F, -4.0F};
  p.group_eq.bands[1] = {true, BandType::kPeaking, 60.0F, 1.5F, 3.0F};
  return p;
}

}  // namespace

TEST_CASE("response_01_the_drawn_curve_is_the_measured_response_of_the_chain", "[dsp][response]") {
  const auto points = log_spaced(20.0, 20000.0, 31);
  REQUIRE(points.front() == 20.0);
  REQUIRE(std::abs(points.back() - 20000.0) < 1e-6);
  const auto flat = played(ChainParams{});

  ChainParams sub;
  sub.crossover = {0.0F, 120.0F, 48};
  sub.eq.bands[0] = {true, BandType::kPeaking, 45.0F, 1.2F, 4.0F};
  ChainParams bypassed = shaped();
  bypassed.eq_bypass = true;
  ChainParams group_bypassed = shaped();
  group_bypassed.group_eq_bypass = true;

  for (const ChainParams& p : {shaped(), sub, bypassed, group_bypassed}) {
    std::vector<double> drawn(points.size());
    chain_response_db(p, kRate, points, drawn);
    const auto measured = played(p);
    std::size_t compared = 0;
    for (std::size_t i = 0; i < points.size(); ++i) {
      const double got = level_db(measured, points[i]) - level_db(flat, points[i]);
      INFO(points[i] << " Hz: drawn " << drawn[i] << " dB, measured " << got << " dB");
      if (drawn[i] > -70.0) {
        REQUIRE(std::abs(got - drawn[i]) < 0.5);
        ++compared;
      } else {
        REQUIRE(got < -60.0);  // too far down to measure against the chain's own noise; it is far down
      }
    }
    REQUIRE(compared >= 12);
  }
  // The bypasses change the curve, and only by their own equaliser.
  std::vector<double> all(31);
  std::vector<double> without(31);
  chain_response_db(shaped(), kRate, points, all);
  chain_response_db(bypassed, kRate, points, without);
  for (std::size_t i = 0; i < 31; ++i) {
    REQUIRE(std::abs((all[i] - without[i]) - eq_response_db(shaped().eq, points[i], kRate)) < 1e-9);
  }
}

TEST_CASE("the response of nothing is flat, and of one band is that band", "[dsp][response]") {
  const auto points = log_spaced(20.0, 20000.0, 31);
  std::vector<double> db(31, 1.0);
  chain_response_db(ChainParams{}, kRate, points, db);
  for (const double v : db) REQUIRE(std::abs(v) < 1e-9);
  EqSettings eq;
  eq.bands[2] = {true, BandType::kPeaking, 1000.0F, 1.0F, 6.0F};
  REQUIRE(std::abs(eq_response_db(eq, 1000.0, kRate) - 6.0) < 0.01);
  REQUIRE(std::abs(eq_response_db(eq, 30.0, kRate)) < 0.1);
  REQUIRE(std::abs(crossover_response_db({100.0F, 0.0F, 24}, 100.0, kRate) + 6.02) < 0.01);
  REQUIRE(std::abs(crossover_response_db({0.0F, 100.0F, 48}, 100.0, kRate) + 6.02) < 0.01);
  // A shorter output span decides how many points are written.
  std::vector<double> few(3, 99.0);
  chain_response_db(ChainParams{}, kRate, points, few);
  REQUIRE(few == std::vector<double>{0.0, 0.0, 0.0});
}
