// Fft: in-place iterative radix-2 complex FFT. Self-contained, no dependency.
// Contract: size must be a power of two; inverse() includes the 1/N scaling.
// Thread-safety: an Fft holds precomputed twiddles and may be used from one thread at a time.
#pragma once

#include <complex>
#include <cstddef>
#include <span>
#include <vector>

namespace huysync::calibration {

class Fft {
 public:
  explicit Fft(std::size_t size);
  [[nodiscard]] std::size_t size() const noexcept { return n_; }
  void forward(std::span<std::complex<double>> data) const;
  void inverse(std::span<std::complex<double>> data) const;

 private:
  void transform(std::span<std::complex<double>> data, bool inverse) const;
  std::size_t n_;
  std::vector<std::complex<double>> twiddles_;
  std::vector<std::size_t> bitrev_;
};

std::size_t next_pow2(std::size_t n) noexcept;

}  // namespace huysync::calibration
