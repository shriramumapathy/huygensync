// Hearing profile: an equaliser from a simple hearing check. For each frequency the listener gives the
// quietest test-tone level they heard (dBFS, on their own headphones). Headphones are not calibrated, so
// only the differences between frequencies are used: a frequency heard N dB worse than the best one gets
// half of N as a boost (the "half-gain" rule hearing aids start from), never more than 12 dB.
// Not a medical test, and the UIs say so.
// Thread-safety: pure functions. Not real-time safe.
#pragma once

#include <span>

#include "huysync/dsp/biquad_eq.hpp"
#include "huysync/util/result.hpp"

namespace huysync::dsp {

struct HearingPoint {
  double hz = 1000.0;
  double level_db = -60.0;  // the quietest level heard, dBFS
};

inline constexpr double kMinHearingHz = 125.0;
inline constexpr double kMaxHearingHz = 8000.0;
inline constexpr double kMaxHearingBoostDb = 12.0;
inline constexpr std::size_t kMinHearingPoints = 3;
inline constexpr std::size_t kMaxHearingPoints = 8;

// 3..8 points at distinct frequencies within 125 Hz..8 kHz, levels within -100..0 dBFS. One band per
// point: peaking an octave wide, a high shelf at 6 kHz and above; a point that needs no boost has no band.
Result<EqSettings> hearing_eq(std::span<const HearingPoint> points);

}  // namespace huysync::dsp
