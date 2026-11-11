// Internal: the built-in resampler implementations behind make_resampler().
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "huysync/dsp/resampler.hpp"

namespace huysync::dsp::detail {

// Shared buffering and position bookkeeping; subclasses provide the interpolation kernel.
class BufferedResampler : public Resampler {
 public:
  BufferedResampler(std::uint32_t channels, std::size_t half_taps, std::size_t max_block);

  [[nodiscard]] std::uint32_t channels() const noexcept override { return channels_; }
  void set_ratio(double ratio) noexcept override;
  [[nodiscard]] double ratio() const noexcept override { return ratio_; }
  void reset(double initial_position) noexcept override;
  ResampleResult process(std::span<const float> in, std::span<float> out) noexcept override;
  [[nodiscard]] double position() const noexcept override { return pos_; }
  [[nodiscard]] std::size_t input_needed(std::size_t out_frames) const noexcept override;
  [[nodiscard]] std::size_t lookahead() const noexcept override { return half_; }
  [[nodiscard]] std::size_t max_input_block() const noexcept override { return max_block_; }

 protected:
  // Writes one output frame interpolated at fraction `frac` after input frame `base`, where `base` points
  // into the buffer at the first tap (index floor(pos) - half + 1). HUYSYNC_RT
  virtual void interpolate(const float* base, double frac, float* out) const noexcept = 0;
  std::uint32_t channels_;
  std::size_t half_;

 private:
  std::size_t max_block_;
  std::size_t capacity_;    // frames
  std::vector<float> buf_;  // interleaved; buf_[0] is absolute input index buf_start_
  std::int64_t buf_start_ = 0;
  std::int64_t fed_ = 0;  // absolute index one past the last frame fed
  double pos_ = 0.0;
  double ratio_ = 1.0;
};

class CubicResampler final : public BufferedResampler {
 public:
  CubicResampler(std::uint32_t channels, std::size_t max_block);

 protected:
  void interpolate(const float* base, double frac, float* out) const noexcept override;
};

class SincResampler final : public BufferedResampler {
 public:
  SincResampler(std::uint32_t channels, std::size_t taps, double cutoff, double kaiser_beta,
                std::size_t phases, std::size_t max_block);

 protected:
  void interpolate(const float* base, double frac, float* out) const noexcept override;

 private:
  std::size_t taps_;
  std::size_t phases_;
  std::vector<float> table_;  // (phases_ + 1) rows of taps_ coefficients
};

}  // namespace huysync::dsp::detail
