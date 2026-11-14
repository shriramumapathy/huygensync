#include "huysync/api/spectrum.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace huysync::api {
namespace {
constexpr double kLowHz = 40.0;
constexpr double kHighHz = 16000.0;
}  // namespace

SpectrumAnalyzer::SpectrumAnalyzer(double rate)
    : fft_(dsp::kScopeFrames), window_(dsp::kScopeFrames), work_(dsp::kScopeFrames) {
  const auto n = static_cast<double>(dsp::kScopeFrames);
  for (std::size_t i = 0; i < dsp::kScopeFrames; ++i) {
    window_[i] = 0.5 - 0.5 * std::cos(2.0 * std::numbers::pi * static_cast<double>(i) / n);
    window_power_ += window_[i] * window_[i];
  }
  const double bin_hz = rate / n;
  const std::size_t nyquist = dsp::kScopeFrames / 2;
  for (std::size_t b = 0; b < kSpectrumBands; ++b) {
    const double lo = kLowHz * std::pow(kHighHz / kLowHz, static_cast<double>(b) / kSpectrumBands);
    const double hi = kLowHz * std::pow(kHighHz / kLowHz, static_cast<double>(b + 1) / kSpectrumBands);
    centres_[b] = std::sqrt(lo * hi);
    first_[b] = std::min(nyquist, static_cast<std::size_t>(std::ceil(lo / bin_hz)));
    last_[b] = std::min(nyquist, static_cast<std::size_t>(std::ceil(hi / bin_hz)));
    if (last_[b] <= first_[b]) {
      first_[b] = std::min(nyquist - 1, static_cast<std::size_t>(std::llround(centres_[b] / bin_hz)));
      last_[b] = first_[b] + 1;
    }
  }
}

std::array<float, kSpectrumBands> SpectrumAnalyzer::analyze(const dsp::ScopeBlock& block) {
  for (std::size_t i = 0; i < dsp::kScopeFrames; ++i) {
    work_[i] = std::complex<double>(static_cast<double>(block.mono[i]) * window_[i], 0.0);
  }
  fft_.forward(work_);
  std::array<float, kSpectrumBands> out{};
  for (std::size_t b = 0; b < kSpectrumBands; ++b) {
    double power = 0.0;
    for (std::size_t k = first_[b]; k < last_[b]; ++k) power += std::norm(work_[k]);
    // Mean square of the part of the signal in this band; a full-scale sine has 0.5.
    const double mean_square = 2.0 * power / (static_cast<double>(dsp::kScopeFrames) * window_power_);
    const double db = mean_square > 0.0 ? 10.0 * std::log10(mean_square / 0.5) : kSpectrumFloorDb;
    out[b] = static_cast<float>(std::max<double>(db, kSpectrumFloorDb));
  }
  return out;
}

}  // namespace huysync::api
