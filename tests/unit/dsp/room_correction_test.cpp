#include "huysync/dsp/room_correction.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

#include "huysync/calibration/response.hpp"
#include "huysync/dsp/response.hpp"

using namespace huysync;
using namespace huysync::dsp;

namespace {

EqSettings room(std::initializer_list<EqBand> bands) {
  EqSettings eq;
  std::size_t i = 0;
  for (const auto& b : bands) eq.bands[i++] = b;
  return eq;
}

std::vector<double> response_of(const EqSettings& eq, const std::vector<double>& hz, double level_db = 0.0) {
  std::vector<double> db;
  for (const double f : hz) db.push_back(level_db + eq_response_db(eq, f, 48000.0));
  return db;
}

double max_eq_db(const EqSettings& eq, const std::vector<double>& hz) {
  double top = -1e9;
  for (const double f : hz) top = std::max(top, eq_response_db(eq, f, 48000.0));
  return top;
}

}  // namespace

TEST_CASE("a coloured response is corrected to within 2 dB of flat from 100 Hz to 10 kHz", "[dsp][room]") {
  const auto hz = calibration::response_grid();
  const EqSettings rooms[] = {
      room({{true, BandType::kPeaking, 120.0F, 2.0F, 8.0F},        // a room mode
            {true, BandType::kHighShelf, 6000.0F, 0.7F, -5.0F}}),  // a dull top
      room({{true, BandType::kPeaking, 400.0F, 3.0F, 6.0F},
            {true, BandType::kPeaking, 2000.0F, 1.5F, -4.0F},
            {true, BandType::kLowShelf, 150.0F, 0.7F, 3.0F}}),
      room({}),  // already flat: nothing to do
  };
  for (const auto& r : rooms) {
    const auto measured = response_of(r, hz, -23.0);
    const auto eq = fit_correction(hz, measured);
    const auto after = corrected_db(hz, measured, eq);
    INFO("before " << deviation_db(hz, measured, 100.0, 10000.0) << " dB, after "
                   << deviation_db(hz, after, 100.0, 10000.0) << " dB");
    REQUIRE(deviation_db(hz, after, 100.0, 10000.0) <= 2.0);
    REQUIRE(max_eq_db(eq, hz) <= 6.0 + 0.1);
    REQUIRE(validate(eq));
  }
  REQUIRE_FALSE(fit_correction(hz, response_of(room({}), hz)).bands[0].enabled);
}

TEST_CASE("boosts are capped: a deep dip is only partly filled", "[dsp][room]") {
  const auto hz = calibration::response_grid();
  const auto measured = response_of(room({{true, BandType::kPeaking, 1000.0F, 2.0F, -20.0F}}), hz);
  const auto eq = fit_correction(hz, measured);
  REQUIRE(max_eq_db(eq, hz) <= 6.0 + 0.1);
  REQUIRE(max_eq_db(eq, hz) > 4.0);  // it does fill some of it
  CorrectionConfig gentle;
  gentle.max_boost_db = 3.0;
  REQUIRE(max_eq_db(fit_correction(hz, measured, gentle), hz) <= 3.0 + 0.1);
}

TEST_CASE("level matching turns every speaker down to the quietest", "[dsp][room]") {
  const std::vector<double> levels{-20.0, -26.5, -23.0};
  const auto g = level_match(levels);
  REQUIRE(g == std::vector<double>{-6.5, 0.0, -3.5});
  REQUIRE(level_match({}).empty());
}
