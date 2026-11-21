#include "huysync/dsp/hearing.hpp"

#include <algorithm>

namespace huysync::dsp {

Result<EqSettings> hearing_eq(std::span<const HearingPoint> points) {
  if (points.size() < kMinHearingPoints || points.size() > kMaxHearingPoints) {
    return Error{ErrorCode::kInvalidArgument, "a hearing check has 3 to 8 frequencies"};
  }
  double best = 0.0;
  bool first = true;
  for (std::size_t i = 0; i < points.size(); ++i) {
    const auto& p = points[i];
    if (!(p.hz >= kMinHearingHz && p.hz <= kMaxHearingHz))
      return Error{ErrorCode::kOutOfRange, "hearing check frequencies must be within 125..8000 Hz"};
    if (!(p.level_db >= -100.0 && p.level_db <= 0.0))
      return Error{ErrorCode::kOutOfRange, "hearing check levels must be within -100..0 dBFS"};
    for (std::size_t j = 0; j < i; ++j) {
      if (points[j].hz == p.hz) return Error{ErrorCode::kInvalidArgument, "a frequency is listed twice"};
    }
    if (first || p.level_db < best) best = p.level_db;
    first = false;
  }
  EqSettings eq;
  std::size_t n = 0;
  for (const auto& p : points) {
    const double boost = std::min(kMaxHearingBoostDb, 0.5 * (p.level_db - best));
    if (boost < 0.5) continue;  // heard about as well as the best: nothing to do
    EqBand b;
    b.enabled = true;
    b.type = p.hz >= 6000.0 ? BandType::kHighShelf : BandType::kPeaking;
    b.frequency_hz = static_cast<float>(p.hz);
    b.q = b.type == BandType::kHighShelf ? 0.707F : 1.4F;  // Q 1.4: about an octave wide
    b.gain_db = static_cast<float>(boost);
    eq.bands[n++] = b;
  }
  return eq;
}

}  // namespace huysync::dsp
