// Pure part of the mixer step of the takeover: which controls of a sound card the daemon sets, to what, and
// the one-line text that records what was there before. No ALSA here; tested without a sound card.
//   The desktop's sound server mutes a card's outputs when it lets go of it and restores its own microphone
//   gain (often the maximum, which clips a calibration recording). So for a card the daemon holds:
//     - the playback switches of the usual output controls (Master, Speaker, Headphone, ...) are turned on;
//     - the capture switch of the microphone is turned on and its gain set to 60 % of its range;
//     - microphone boosts are set to their minimum;
//     - a headphone volume the sound server left at (or near) silence is raised to 80 % of its range. On a
//       laptop the desktop zeroes the headphone path while the speakers are its output, and nothing else
//       would ever turn it up again. Every other playback volume stays as it was;
//     - the codec's "Auto-Mute Mode" is recorded, because the jack route sets it.
//   jack_route_targets() then switches speakers and headphones for the route the user chose. It touches
//   only controls mixer_targets() recorded, so release puts all of them back.
// Thread-safety: free functions on values. Not real-time safe.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/device/device_ownership.hpp"
#include "huysync/util/result.hpp"

namespace huysync::backends::linux_ownership {

// kEnum: an enumerated control (one value per channel, the index of its item), e.g. "Auto-Mute Mode".
enum class MixerControl : std::uint8_t {
  kPlaybackSwitch,
  kCaptureSwitch,
  kPlaybackVolume,
  kCaptureVolume,
  kEnum
};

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
  std::vector<long> enum_value = {};         // the chosen item, per channel
  std::vector<std::string> enum_items = {};  // the items' names, in order
};

inline constexpr std::size_t kMaxMixerChannels = 32;
inline constexpr std::size_t kMaxMixerSettings = 64;

// What the daemon wants for this card: every control it manages that the card has, with the value it is
// to have. Empty when the card has none of them.
std::vector<MixerSetting> mixer_targets(const std::vector<MixerElement>& elements);
// When the kernel gave the headphone jack its own PCM (the generic HDA driver's "indep_hp"), the card has an
// "Independent HP" control: turned on, with automatic muting off and both outputs unmuted, the speakers and
// the jack are two outputs that play at once. Empty when the card has no such control.
std::vector<MixerSetting> independent_targets(const std::vector<MixerElement>& elements);
// What `route` needs: the playback switches of "Speaker" and "Headphone" and the codec's "Auto-Mute Mode"
// (kAuto: its first item that is not "Disabled", so the codec mutes the speakers while headphones are
// plugged in; otherwise "Disabled"). Empty when the card has neither a speaker nor a headphone control.
std::vector<MixerSetting> jack_route_targets(const std::vector<MixerElement>& elements,
                                             device::JackRoute route);
// The present values of exactly the controls in `targets`: what undo has to put back.
std::vector<MixerSetting> current_settings(const std::vector<MixerElement>& elements,
                                           const std::vector<MixerSetting>& targets);

// "Master:0:ps=0|Capture:0:cv=63,63". Empty if a name cannot be written in the record's plain alphabet or
// the text would pass `max_size`; such a card's mixer is then left alone.
std::string format_mixer_settings(const std::vector<MixerSetting>& settings, std::size_t max_size);
// Strict: anything format_mixer_settings() would not have written is refused.
Result<std::vector<MixerSetting>> parse_mixer_settings(std::string_view text);

}  // namespace huysync::backends::linux_ownership
