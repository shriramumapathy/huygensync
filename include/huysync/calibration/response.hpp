// Response: what a speaker does to each frequency at the listening position, from one recorded sweep.
// The recording around the sweep's arrival is divided by the sweep in the frequency domain (deconvolution)
// and the result is averaged over 1/6 octave around each point of a fixed grid. Only points well inside the
// sweep's band are reported. The absolute level includes the microphone's gain, which is the same for every
// speaker, so levels compare between speakers and not with anything else.
// Thread-safety: pure functions. Not real-time safe (allocates).
#pragma once

#include <span>
#include <string>
#include <vector>

#include "huysync/util/types.hpp"

namespace huysync::calibration {

// 1/6 octave from 50 Hz to 16 kHz.
std::vector<double> response_grid();

struct Response {
  bool ok = false;
  std::vector<double> hz;
  std::vector<double> db;
  std::string reason;
};

// `arrival_s`: where the reference starts in the recording. `f_lo`..`f_hi`: the sweep's band.
Response measure_response(std::span<const float> recording, double rate, double arrival_s,
                          std::span<const float> reference, double f_lo, double f_hi,
                          Duration tail = std::chrono::milliseconds(250));
// The power average of several measurements of one speaker (on the same grid).
Response average(std::span<const Response> repeats);
// The mean level from 200 Hz to 4 kHz, in dB: where every speaker plays and the ear is most sensitive.
double level_db(const Response& r);

}  // namespace huysync::calibration
