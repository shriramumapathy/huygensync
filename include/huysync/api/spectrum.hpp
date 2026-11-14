// SpectrumAnalyzer: turns the last frames an output played into levels in 24 bands from 40 Hz to 16 kHz,
// spaced evenly on a logarithmic frequency axis.
// Contract: a full-scale sine reads 0 dB in the band that holds it; silence reads kSpectrumFloorDb. The
// window is 2048 frames, so at 48 kHz a tone is about 90 Hz wide: below some 300 Hz the bands are narrower
// than that and a tone shows in its neighbours as well, a few dB lower in each. Runs on the control thread
// from a copy of the output's scope block, never on an audio thread.
// Thread-safety: one thread at a time. Not real-time safe.
#pragma once

#include <array>
#include <complex>
#include <vector>

#include "huysync/calibration/fft.hpp"
#include "huysync/dsp/meter.hpp"

namespace huysync::api {

inline constexpr std::size_t kSpectrumBands = 24;
inline constexpr float kSpectrumFloorDb = -120.0F;

class SpectrumAnalyzer {
 public:
  explicit SpectrumAnalyzer(double rate = 48000.0);
  // The centre frequency of each band, in Hz.
  [[nodiscard]] const std::array<double, kSpectrumBands>& centres() const noexcept { return centres_; }
  [[nodiscard]] std::array<float, kSpectrumBands> analyze(const dsp::ScopeBlock& block);

 private:
  calibration::Fft fft_;
  std::vector<double> window_;
  double window_power_ = 0.0;
  std::vector<std::complex<double>> work_;
  std::array<double, kSpectrumBands> centres_{};
  // Bins [first, last) of each band; an empty band (narrower than a bin) holds the bin nearest its centre.
  std::array<std::size_t, kSpectrumBands> first_{};
  std::array<std::size_t, kSpectrumBands> last_{};
};

}  // namespace huysync::api
