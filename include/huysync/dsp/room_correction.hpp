// Room correction: from each speaker's measured response at the listening position, an equaliser that
// flattens it, and gains that make every speaker equally loud there.
// Contract: fit_correction places peaking bands one at a time where the response is furthest from its own
// average (inside low_hz..high_hz), each as wide as the deviation, then refines their gains together. The
// equaliser never adds more than max_boost_db anywhere, nor cuts more than max_cut_db: a dip that needs
// more (a room null, a speaker that does not play that low) stays partly uncorrected rather than driving the
// speaker hard. level_match only turns speakers down, to the quietest.
// Thread-safety: pure functions. Not real-time safe (allocates).
#pragma once

#include <span>
#include <vector>

#include "huysync/dsp/biquad_eq.hpp"

namespace huysync::dsp {

struct CorrectionConfig {
  double low_hz = 100.0;
  double high_hz = 10000.0;
  double max_boost_db = 6.0;
  double max_cut_db = 15.0;
  std::size_t max_bands = 8;   // of kMaxEqBands; leaves room for the user's own
  double tolerance_db = 0.75;  // deviations smaller than this are left alone
  double rate = 48000.0;
};

EqSettings fit_correction(std::span<const double> hz, std::span<const double> db,
                          const CorrectionConfig& c = {});
// `db` with `eq` applied, on the same points.
std::vector<double> corrected_db(std::span<const double> hz, std::span<const double> db, const EqSettings& eq,
                                 double rate = 48000.0);
// The largest distance from flat (from the mean inside low_hz..high_hz), in dB.
double deviation_db(std::span<const double> hz, std::span<const double> db, double low_hz, double high_hz);
// Gains in dB, all <= 0, that bring every level down to the quietest.
std::vector<double> level_match(std::span<const double> levels_db);

}  // namespace huysync::dsp
