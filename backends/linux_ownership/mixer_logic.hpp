// Pure part of the mixer step of the takeover: which controls of a sound card the daemon sets, to what, and
// the one-line text that records what was there before. No ALSA here; tested without a sound card.
//   The desktop's sound server mutes a card's outputs when it lets go of it and restores its own microphone
//   gain (often the maximum, which clips a calibration recording). So for a card the daemon holds:
//     - the playback switches of the usual output controls (Master, Speaker, Headphone, ...) are turned on;
//     - the capture switch of the microphone is turned on and its gain set to 60 % of its range;
//     - microphone boosts are set to their minimum.
//   Playback volumes are never changed: nothing gets louder than the user left it.
// Thread-safety: free functions on values. Not real-time safe.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/util/result.hpp"

namespace huysync::backends::linux_ownership {

enum class MixerControl : std::uint8_t { kPlaybackSwitch, kCaptureSwitch, kPlaybackVolume, kCaptureVolume };

// One control of one mixer element, with a value per channel.
struct MixerSetting {
  std::string name;  // the element, e.g. "Master"
  unsigned index = 0;
  MixerControl control = MixerControl::kPlaybackSwitch;
  std::vector<long> values;
  friend bool operator==(const MixerSetting&, const MixerSetting&) = default;
};

// A mixer element as the card reports it. An empty value list means the element has no such control.
struct MixerElement {
  std::string name;
  unsigned index = 0;
  std::vector<long> playback_switch = {};
  std::vector<long> capture_switch = {};
  std::vector<long> playback_volume = {};
  long playback_min = 0;
  long playback_max = 0;
  std::vector<long> capture_volume = {};
  long capture_min = 0;
  long capture_max = 0;
};

inline constexpr std::size_t kMaxMixerChannels = 32;
inline constexpr std::size_t kMaxMixerSettings = 64;

// What the daemon wants for this card: every control it manages that the card has, with the value it is
// to have. Empty when the card has none of them.
std::vector<MixerSetting> mixer_targets(const std::vector<MixerElement>& elements);
// The present values of exactly the controls in `targets`: what undo has to put back.
std::vector<MixerSetting> current_settings(const std::vector<MixerElement>& elements,
                                           const std::vector<MixerSetting>& targets);

// "Master:0:ps=0|Capture:0:cv=63,63". Empty if a name cannot be written in the record's plain alphabet or
// the text would pass `max_size`; such a card's mixer is then left alone.
std::string format_mixer_settings(const std::vector<MixerSetting>& settings, std::size_t max_size);
// Strict: anything format_mixer_settings() would not have written is refused.
Result<std::vector<MixerSetting>> parse_mixer_settings(std::string_view text);

}  // namespace huysync::backends::linux_ownership
