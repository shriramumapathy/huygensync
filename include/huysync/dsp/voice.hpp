// VoiceProcessor: clearer dialogue and a mono downmix, once on the source before it is shared by the
// outputs.
//   dialogue  mid/side: the mid (where voices sit in a mix) gets a presence lift around 2.5 kHz, and the
//             side (ambience, music spread wide) is lowered. `amount` 0..1 scales both: at 1, +6 dB of
//             presence and -6 dB of side.
//   mono      both channels carry (L+R)/2, after the dialogue stage. For one ear, or speakers far apart.
// Contract: a settings change glides (the side gain over about 20 ms, the presence filter through
// BiquadEq's crossfade), so it never clicks. With both off the signal passes bit-exact.
// Thread-safety: not thread-safe; owned by the ingest thread. Real-time safe: set and process. Memory is
// allocated in the constructor.
#pragma once

#include <cstddef>
#include <span>
#include <vector>

#include "huysync/dsp/biquad_eq.hpp"

namespace huysync::dsp {

struct VoiceSettings {
  bool dialogue = false;
  double amount = 0.5;  // 0..1
  bool mono = false;
  bool operator==(const VoiceSettings&) const noexcept = default;
};

// amount within 0..1.
Status validate(const VoiceSettings& s);

class VoiceProcessor {
 public:
  static constexpr double kPresenceHz = 2500.0;
  static constexpr double kMaxPresenceDb = 6.0;
  static constexpr double kMaxSideCutDb = 6.0;

  VoiceProcessor(double rate, std::size_t max_frames);
  void set(const VoiceSettings& s) noexcept;  // HUYSYNC_RT
  // In place, interleaved stereo, at most max_frames frames per call. HUYSYNC_RT
  void process(std::span<float> stereo) noexcept;
  [[nodiscard]] const VoiceSettings& settings() const noexcept { return s_; }

 private:
  VoiceSettings s_{};
  BiquadEq presence_;
  std::vector<float> side_;  // the side of the block being processed
  double side_gain_ = 1.0;   // applied now; glides to side_target_
  double side_target_ = 1.0;
  double glide_;  // per-sample coefficient of the side gain's glide
};

}  // namespace huysync::dsp
