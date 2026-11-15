#include "huysync/dsp/room_correction.hpp"

#include <algorithm>
#include <cmath>

#include "huysync/dsp/response.hpp"

namespace huysync::dsp {
namespace {

constexpr int kRefineRounds = 12;
constexpr double kMinWidthOct = 1.0 / 6.0;

bool inside(double f, const CorrectionConfig& c) { return f >= c.low_hz && f <= c.high_hz; }

double mean_in(std::span<const double> hz, std::span<const double> db, double lo, double hi) {
  double sum = 0.0;
  int n = 0;
  for (std::size_t i = 0; i < hz.size(); ++i) {
    if (hz[i] >= lo && hz[i] <= hi) {
      sum += db[i];
      ++n;
    }
  }
  return n == 0 ? 0.0 : sum / n;
}

// Q of a peaking band `octaves` wide (RBJ's bandwidth relation).
float q_for(double octaves) {
  const double w = std::pow(2.0, std::max(octaves, kMinWidthOct));
  return static_cast<float>(std::clamp(std::sqrt(w) / (w - 1.0), 0.4, 6.0));
}

double eq_at(const EqSettings& eq, double hz, double rate) { return eq_response_db(eq, hz, rate); }

// The residual: how far the response with `eq` is from flat, at each point.
std::vector<double> residual(std::span<const double> hz, std::span<const double> dev, const EqSettings& eq,
                             double rate) {
  std::vector<double> r(hz.size());
  for (std::size_t i = 0; i < hz.size(); ++i) r[i] = dev[i] + eq_at(eq, hz[i], rate);
  return r;
}

// Keeps the whole equaliser within the boost and cut limits by scaling the bands that push it out.
void respect_limits(EqSettings& eq, std::span<const double> hz, const CorrectionConfig& c) {
  for (int round = 0; round < 40; ++round) {
    double top = -1e9;
    double bottom = 1e9;
    for (const double f : hz) {
      const double e = eq_at(eq, f, c.rate);
      top = std::max(top, e);
      bottom = std::min(bottom, e);
    }
    const bool over = top > c.max_boost_db + 0.05;
    const bool under = bottom < -c.max_cut_db - 0.05;
    if (!over && !under) return;
    for (auto& b : eq.bands) {
      if (b.enabled && ((over && b.gain_db > 0.0F) || (under && b.gain_db < 0.0F))) b.gain_db *= 0.9F;
    }
  }
}

}  // namespace

EqSettings fit_correction(std::span<const double> hz, std::span<const double> db, const CorrectionConfig& c) {
  EqSettings eq;
  const std::size_t n = std::min(hz.size(), db.size());
  const double mean = mean_in(hz.first(n), db.first(n), c.low_hz, c.high_hz);
  std::vector<double> dev(n);
  for (std::size_t i = 0; i < n; ++i) dev[i] = db[i] - mean;
  const std::span<const double> f = hz.first(n);
  std::size_t used = 0;
  const std::size_t limit = std::min(c.max_bands, kMaxEqBands);
  while (used < limit) {
    const auto r = residual(f, dev, eq, c.rate);
    std::size_t at = n;
    for (std::size_t i = 0; i < n; ++i) {
      if (inside(f[i], c) && (at == n || std::abs(r[i]) > std::abs(r[at]))) at = i;
    }
    if (at == n || std::abs(r[at]) < c.tolerance_db) break;
    // As wide as the part of the residual on the same side and at least half as deep.
    std::size_t left = at;
    std::size_t right = at;
    while (left > 0 && r[left - 1] * r[at] > 0.0 && std::abs(r[left - 1]) >= std::abs(r[at]) / 2.0) --left;
    while (right + 1 < n && r[right + 1] * r[at] > 0.0 && std::abs(r[right + 1]) >= std::abs(r[at]) / 2.0)
      ++right;
    const double octaves = std::log2(f[right] / f[left]) + kMinWidthOct;
    // A boost may use only what the bands already there have left of the limit.
    const double gain = r[at] < 0.0
                            ? std::min(-r[at], std::max(0.0, c.max_boost_db - eq_at(eq, f[at], c.rate)))
                            : std::max(-r[at], -c.max_cut_db);
    if (std::abs(gain) < 0.25) break;  // against the limit already: nothing more to do here
    eq.bands[used] =
        EqBand{true, BandType::kPeaking, static_cast<float>(f[at]), q_for(octaves), static_cast<float>(gain)};
    ++used;
  }
  // The bands overlap; settle their gains together against the residual at their centres.
  for (int round = 0; round < kRefineRounds; ++round) {
    for (std::size_t b = 0; b < used; ++b) {
      const double centre = eq.bands[b].frequency_hz;
      const double rr = mean_in(f, residual(f, dev, eq, c.rate), centre / 1.06, centre * 1.06);
      eq.bands[b].gain_db = static_cast<float>(
          std::clamp(static_cast<double>(eq.bands[b].gain_db) - 0.6 * rr, -c.max_cut_db, c.max_boost_db));
    }
    respect_limits(eq, f, c);
  }
  return eq;
}

std::vector<double> corrected_db(std::span<const double> hz, std::span<const double> db, const EqSettings& eq,
                                 double rate) {
  std::vector<double> out(std::min(hz.size(), db.size()));
  for (std::size_t i = 0; i < out.size(); ++i) out[i] = db[i] + eq_at(eq, hz[i], rate);
  return out;
}

double deviation_db(std::span<const double> hz, std::span<const double> db, double low_hz, double high_hz) {
  const double mean = mean_in(hz, db, low_hz, high_hz);
  double worst = 0.0;
  for (std::size_t i = 0; i < hz.size() && i < db.size(); ++i) {
    if (hz[i] >= low_hz && hz[i] <= high_hz) worst = std::max(worst, std::abs(db[i] - mean));
  }
  return worst;
}

std::vector<double> level_match(std::span<const double> levels_db) {
  if (levels_db.empty()) return {};
  const double quietest = *std::min_element(levels_db.begin(), levels_db.end());
  std::vector<double> g;
  for (const double l : levels_db) g.push_back(quietest - l);
  return g;
}

}  // namespace huysync::dsp
