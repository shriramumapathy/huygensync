// OutputChain: the fixed per-output processing order
//   matrix -> crossover -> EQ -> hearing EQ -> group EQ -> compressor -> gain -> fade -> limiter -> meter
//                                    (at the timeline rate, on frames as they are pulled)
//   -> resampler                     (drift correction and rate conversion to the device)
//   -> dither                        (to the device's bit depth)
//   -> clamp to full scale           (resampling a limited signal can overshoot between its samples)
// Contract: render() produces exactly the requested number of device frames, pulling as many timeline
// frames from the InputFetcher as the resampler needs. Every timeline frame passes the pre-resampler
// stages exactly once. position() maps the next device frame to a fractional input index.
// Thread-safety: not thread-safe; owned by one output thread. Real-time safe: set_params, set_ratio,
// reset, render. All memory is allocated in the constructor.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "huysync/dsp/biquad_eq.hpp"
#include "huysync/dsp/compressor.hpp"
#include "huysync/dsp/crossover.hpp"
#include "huysync/dsp/meter.hpp"
#include "huysync/dsp/mix_matrix.hpp"
#include "huysync/dsp/processors.hpp"
#include "huysync/dsp/resampler.hpp"
#include "huysync/dsp/upmix.hpp"

namespace huysync::dsp {

// Supplies consecutive timeline frames (interleaved stereo). Implemented by the output worker.
class InputFetcher {
 public:
  virtual ~InputFetcher() = default;
  virtual void fetch(std::span<float> dst) noexcept = 0;  // HUYSYNC_RT
};

struct ChainConfig {
  double timeline_rate = 48000.0;
  double device_rate = 48000.0;
  ResamplerQuality quality = ResamplerQuality::kBalanced;
  std::size_t max_block_frames = 2048;  // largest device block render() is asked for at once
  int device_bits = 0;                  // 0: float device, no dither
  std::uint32_t dither_seed = 0x1234567U;
  double fade_in_ms = 0.0;  // how long fade_in() takes to reach full level; 0: fade_in() does nothing
};

// Everything the control side can change while playing. Fixed size: it travels through a Mailbox.
struct ChainParams {
  UpmixSettings upmix{};  // surround from stereo (P26): which part this output plays; before the matrix
  MixSettings mix{};
  float gain = 1.0F;         // linear, already range-checked by the API
  float master_gain = 1.0F;  // group volume; set by the engine
  bool muted = false;
  bool solo = false;
  bool solo_active = false;  // some output of the group is soloed; set by the engine
  CrossoverSettings crossover{};
  EqSettings eq{};
  bool eq_bypass = false;           // the output's own equaliser is skipped (for comparing with and without)
  EqSettings hearing{};             // a listener's hearing profile, kept apart from the output's own EQ
  EqSettings group_eq{};            // the whole group's equaliser; set by the engine
  bool group_eq_bypass = false;     // set by the engine
  CompressorSettings compressor{};  // the group's dynamics (night mode); set by the engine
  // Muted, or left out because another output is soloed.
  [[nodiscard]] bool silent() const noexcept { return muted || (solo_active && !solo); }
  bool operator==(const ChainParams&) const noexcept = default;
};

class OutputChain {
 public:
  explicit OutputChain(const ChainConfig& config);

  void set_params(const ChainParams& p) noexcept;  // HUYSYNC_RT
  // Timeline frames per device frame; nominal is timeline_rate / device_rate. HUYSYNC_RT
  void set_ratio(double ratio) noexcept;
  [[nodiscard]] double nominal_ratio() const noexcept { return nominal_ratio_; }
  // Restart the resampler so the next device frame is interpolated at input index `initial_position`
  // (input index 0 is the next frame the fetcher will deliver). HUYSYNC_RT
  void reset(double initial_position) noexcept;
  // Starts from silence and rises to the set level over fade_in_ms: an output that joins, or comes
  // back, does not burst in. HUYSYNC_RT
  void fade_in() noexcept;
  [[nodiscard]] bool fading() const noexcept { return fade_.ramping(); }
  // HUYSYNC_RT
  void render(std::span<float> out, InputFetcher& in) noexcept;

  [[nodiscard]] double position() const noexcept { return resampler_->position(); }
  [[nodiscard]] std::size_t lookahead() const noexcept { return resampler_->lookahead(); }
  // Timeline frames pulled from the fetcher since the last reset.
  [[nodiscard]] std::int64_t frames_fetched() const noexcept { return fetched_; }
  [[nodiscard]] const ChainParams& params() const noexcept { return params_; }
  [[nodiscard]] const Meter& meter() const noexcept { return meter_; }

 private:
  ChainConfig config_;
  double nominal_ratio_;
  std::unique_ptr<Resampler> resampler_;
  Upmix upmix_;
  MixMatrix mix_;
  Crossover crossover_;
  BiquadEq eq_;
  BiquadEq hearing_;
  BiquadEq group_eq_;
  Compressor compressor_;
  GainRamp gain_;
  GainRamp fade_;  // 1 except during a fade-in, so it leaves the signal bit-exact
  SoftLimiter limiter_;
  Meter meter_;
  Dither dither_;
  ChainParams params_{};
  std::vector<float> scratch_;  // timeline frames on their way into the resampler
  std::int64_t fetched_ = 0;
};

}  // namespace huysync::dsp
