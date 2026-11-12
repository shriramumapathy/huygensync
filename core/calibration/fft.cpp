#include "huysync/calibration/fft.hpp"

#include <bit>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace huysync::calibration {

std::size_t next_pow2(std::size_t n) noexcept { return std::bit_ceil(n < 2 ? std::size_t{2} : n); }

Fft::Fft(std::size_t size) : n_(size), twiddles_(size / 2), bitrev_(size) {
  if (size < 2 || !std::has_single_bit(size)) throw std::invalid_argument("FFT size must be a power of two");
  for (std::size_t k = 0; k < n_ / 2; ++k) {
    const double a = -2.0 * std::numbers::pi * static_cast<double>(k) / static_cast<double>(n_);
    twiddles_[k] = {std::cos(a), std::sin(a)};
  }
  const auto bits = static_cast<unsigned>(std::countr_zero(n_));
  for (std::size_t i = 0; i < n_; ++i) {
    std::size_t r = 0;
    for (unsigned b = 0; b < bits; ++b) r |= ((i >> b) & 1U) << (bits - 1 - b);
    bitrev_[i] = r;
  }
}

void Fft::transform(std::span<std::complex<double>> d, bool inverse) const {
  if (d.size() != n_) throw std::invalid_argument("FFT input has the wrong size");
  for (std::size_t i = 0; i < n_; ++i) {
    if (i < bitrev_[i]) std::swap(d[i], d[bitrev_[i]]);
  }
  for (std::size_t len = 2; len <= n_; len <<= 1) {
    const std::size_t step = n_ / len;
    for (std::size_t i = 0; i < n_; i += len) {
      for (std::size_t k = 0; k < len / 2; ++k) {
        std::complex<double> w = twiddles_[k * step];
        if (inverse) w = std::conj(w);
        const auto u = d[i + k];
        const auto v = d[i + k + len / 2] * w;
        d[i + k] = u + v;
        d[i + k + len / 2] = u - v;
      }
    }
  }
  if (inverse) {
    const double s = 1.0 / static_cast<double>(n_);
    for (auto& x : d) x *= s;
  }
}

void Fft::forward(std::span<std::complex<double>> data) const { transform(data, false); }
void Fft::inverse(std::span<std::complex<double>> data) const { transform(data, true); }

}  // namespace huysync::calibration
