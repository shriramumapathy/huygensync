// Probe signals for acoustic calibration (architecture section 7).
// Every speaker plays the same exponential sweep, 400 Hz to 8 kHz: a band every A2DP codec and small
// driver passes, and the same band for every speaker so none is measured where its group delay differs
// (finding 27). Speakers are separated in time, not frequency. Low-level pilot noise before the sweep opens
// amplifier mute gates.
// Thread-safety: pure functions.
#pragma once

#include <cstdint>
#include <vector>

#include "huysync/util/types.hpp"

namespace huysync::calibration {

struct SweepConfig {
  double f_start = 400.0;
  double f_end = 8000.0;
  Duration sweep = std::chrono::milliseconds(300);
  Duration pilot = std::chrono::milliseconds(700);
  Duration gap = std::chrono::milliseconds(50);
  Duration fade = std::chrono::milliseconds(5);
  float sweep_amplitude = 0.5F;
  float pilot_amplitude = 0.02F;
  std::uint32_t seed = 0xC0FFEEU;
};

// The sweep alone, at `rate`: the reference for correlation.
std::vector<float> make_sweep(double rate, const SweepConfig& c);
// What a speaker plays: pilot noise, a gap, then the sweep.
std::vector<float> make_probe(double rate, const SweepConfig& c);
// Time from the start of the probe to the start of its sweep.
Duration sweep_offset(const SweepConfig& c) noexcept;

}  // namespace huysync::calibration
