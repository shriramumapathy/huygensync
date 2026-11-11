// Resampler: variable-ratio sample-rate conversion with an exact, fractional input position.
// Contract: `ratio` is input frames consumed per output frame (1.0 = no change, 48000/44100 converts 48 kHz
// to 44.1 kHz). A ratio change takes effect at the next output frame, so the phase is continuous.
// position() is the fractional input index (counted from the first frame fed after reset, offset by the
// value given to reset) at which the next output frame will be interpolated; the interpolation is centred,
// so that index is exactly the input time the output frame represents. This is what lets the engine know
// which timeline position each written frame carries.
// Thread-safety: not thread-safe; one instance per output thread. Real-time safe: set_ratio, process,
// position, input_needed, reset. All memory is allocated by the factory.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace huysync::dsp {

enum class ResamplerQuality { kFast, kBalanced, kBest };

std::string_view to_string(ResamplerQuality q) noexcept;
std::optional<ResamplerQuality> resampler_quality_from_string(std::string_view s) noexcept;

struct ResampleResult {
  std::size_t consumed = 0;  // input frames taken from `in`
  std::size_t produced = 0;  // output frames written to `out`
};

inline constexpr double kMinRatio = 0.25;
inline constexpr double kMaxRatio = 4.0;

class Resampler {
 public:
  virtual ~Resampler() = default;
  [[nodiscard]] virtual std::uint32_t channels() const noexcept = 0;
  // Clamped to [kMinRatio, kMaxRatio]. HUYSYNC_RT
  virtual void set_ratio(double ratio) noexcept = 0;
  [[nodiscard]] virtual double ratio() const noexcept = 0;
  // Forget all input. The next output frame will be interpolated at input index `initial_position`, which
  // must be at least lookahead() - 1 so the filter has history. HUYSYNC_RT
  virtual void reset(double initial_position) noexcept = 0;
  // Takes as much of `in` (interleaved) as fits and produces as many frames into `out` as the input allows.
  // HUYSYNC_RT
  virtual ResampleResult process(std::span<const float> in, std::span<float> out) noexcept = 0;
  [[nodiscard]] virtual double position() const noexcept = 0;
  // Input frames still to be fed before `out_frames` more output frames can be produced. HUYSYNC_RT
  [[nodiscard]] virtual std::size_t input_needed(std::size_t out_frames) const noexcept = 0;
  // Input frames the filter needs beyond the interpolation point (half the filter length).
  [[nodiscard]] virtual std::size_t lookahead() const noexcept = 0;
  // Largest number of input frames one process() call accepts.
  [[nodiscard]] virtual std::size_t max_input_block() const noexcept = 0;
};

// The built-in polyphase resampler. `nominal_ratio` sets the anti-aliasing cutoff (a ratio above 1 lowers
// it); `max_block` is the most input frames one process() call will accept.
std::unique_ptr<Resampler> make_resampler(ResamplerQuality quality, std::uint32_t channels,
                                          double nominal_ratio, std::size_t max_block);

}  // namespace huysync::dsp
