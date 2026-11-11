// Test fetcher: an endless stereo sine (or any per-index function) for OutputChain tests.
#pragma once

#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>

#include "huysync/dsp/output_chain.hpp"

namespace huysync::test {

class SineFetcher final : public dsp::InputFetcher {
 public:
  SineFetcher(double freq_hz, float amplitude, double rate = 48000.0)
      : freq_(freq_hz), amp_(amplitude), rate_(rate) {}
  void fetch(std::span<float> dst) noexcept override {
    for (std::size_t i = 0; i < dst.size() / 2; ++i) {
      const float v = value(static_cast<double>(index_++));
      dst[2 * i] = v;
      dst[2 * i + 1] = v;
    }
  }
  [[nodiscard]] float value(double index) const noexcept {
    return amp_ * static_cast<float>(std::sin(2.0 * std::numbers::pi * freq_ * index / rate_));
  }
  [[nodiscard]] std::int64_t index() const noexcept { return index_; }

 private:
  double freq_;
  float amp_;
  double rate_;
  std::int64_t index_ = 0;
};

}  // namespace huysync::test
