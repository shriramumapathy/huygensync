#include "huysync/dsp/response.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::dsp {

std::vector<double> log_spaced(double lo, double hi, std::size_t n) {
  std::vector<double> hz(n);
  for (std::size_t i = 0; i < n; ++i) {
    const double t = n > 1 ? static_cast<double>(i) / static_cast<double>(n - 1) : 0.0;
    hz[i] = lo * std::pow(hi / lo, t);
  }
  return hz;
}

double eq_response_db(const EqSettings& eq, double hz, double rate) noexcept {
  double db = 0.0;
  for (const auto& band : eq.bands) {
    if (band.enabled) db += magnitude_db(BiquadEq::design(band, rate), hz, rate);
  }
  return db;
}

double crossover_response_db(const CrossoverSettings& crossover, double hz, double rate) noexcept {
  BiquadCascade::Sections sections{};
  const std::uint32_t mask = crossover_sections(crossover, rate, sections);
  double db = 0.0;
  for (std::size_t i = 0; i < kMaxSections; ++i) {
    if ((mask & (1U << i)) != 0) db += magnitude_db(sections[i], hz, rate);
  }
  return db;
}

void chain_response_db(const ChainParams& params, double rate, std::span<const double> hz,
                       std::span<double> db) noexcept {
  const std::size_t n = std::min(hz.size(), db.size());
  for (std::size_t i = 0; i < n; ++i) {
    double sum = crossover_response_db(params.crossover, hz[i], rate);
    if (!params.eq_bypass) sum += eq_response_db(params.eq, hz[i], rate);
    if (!params.group_eq_bypass) sum += eq_response_db(params.group_eq, hz[i], rate);
    db[i] = sum;
  }
}

}  // namespace huysync::dsp
