#include "samplerate_resampler.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include <samplerate.h>

namespace huysync::backends::samplerate {
namespace {

struct SrcDeleter {
  void operator()(SRC_STATE* s) const noexcept { src_delete(s); }
};

class SamplerateResampler final : public dsp::Resampler {
 public:
  SamplerateResampler(dsp::ResamplerQuality q, std::uint32_t channels, std::size_t max_block)
      : channels_(channels == 0 ? 1 : channels), max_block_(std::max<std::size_t>(max_block, 1)) {
    const int type = q == dsp::ResamplerQuality::kBest       ? SRC_SINC_BEST_QUALITY
                     : q == dsp::ResamplerQuality::kBalanced ? SRC_SINC_MEDIUM_QUALITY
                                                             : SRC_SINC_FASTEST;
    int err = 0;
    state_.reset(src_new(type, static_cast<int>(channels_), &err));
    if (!state_) throw std::runtime_error(src_strerror(err));
  }

  [[nodiscard]] std::uint32_t channels() const noexcept override { return channels_; }
  void set_ratio(double ratio) noexcept override {
    ratio_ = std::isfinite(ratio) ? std::clamp(ratio, dsp::kMinRatio, dsp::kMaxRatio) : 1.0;
    // A step change rather than a ramp across the next block keeps position() exact.
    src_set_ratio(state_.get(), 1.0 / ratio_);
  }
  [[nodiscard]] double ratio() const noexcept override { return ratio_; }
  void reset(double initial_position) noexcept override {
    src_reset(state_.get());
    src_set_ratio(state_.get(), 1.0 / ratio_);
    pos_ = initial_position;
  }
  dsp::ResampleResult process(std::span<const float> in, std::span<float> out) noexcept override {
    SRC_DATA d{};
    d.data_in = in.data();
    d.input_frames = static_cast<long>(std::min(in.size() / channels_, max_block_));
    d.data_out = out.data();
    d.output_frames = static_cast<long>(out.size() / channels_);
    d.src_ratio = 1.0 / ratio_;
    d.end_of_input = 0;
    if (src_process(state_.get(), &d) != 0) return {};
    const auto produced = static_cast<std::size_t>(d.output_frames_gen);
    pos_ += static_cast<double>(produced) * ratio_;
    return {static_cast<std::size_t>(d.input_frames_used), produced};
  }
  [[nodiscard]] double position() const noexcept override { return pos_; }
  [[nodiscard]] std::size_t input_needed(std::size_t out_frames) const noexcept override {
    // libsamplerate buffers internally; asking for a little more than the ratio implies is always enough.
    return out_frames == 0
               ? 0
               : static_cast<std::size_t>(std::ceil(static_cast<double>(out_frames) * ratio_)) + 1;
  }
  [[nodiscard]] std::size_t lookahead() const noexcept override { return 1; }
  [[nodiscard]] std::size_t max_input_block() const noexcept override { return max_block_; }

 private:
  std::uint32_t channels_;
  std::size_t max_block_;
  std::unique_ptr<SRC_STATE, SrcDeleter> state_;
  double ratio_ = 1.0;
  double pos_ = 0.0;
};

}  // namespace

std::unique_ptr<dsp::Resampler> make_samplerate_resampler(dsp::ResamplerQuality quality,
                                                          std::uint32_t channels, std::size_t max_block) {
  return std::make_unique<SamplerateResampler>(quality, channels, max_block);
}

}  // namespace huysync::backends::samplerate
