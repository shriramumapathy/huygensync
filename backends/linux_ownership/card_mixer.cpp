#include "card_mixer.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <memory>

#include <alsa/asoundlib.h>

#include "takeover_logic.hpp"

namespace huysync::backends::linux_ownership {

namespace {

constexpr std::size_t kMaxEnumItems = 16;

struct MixerCloser {
  void operator()(snd_mixer_t* m) const noexcept { snd_mixer_close(m); }
};
using MixerPtr = std::unique_ptr<snd_mixer_t, MixerCloser>;

Error alsa_error(const char* what, int err) {
  return Error{ErrorCode::kIo, std::string(what) + ": " + snd_strerror(err)};
}

Result<MixerPtr> open_mixer(const std::string& card) {
  if (reserve_bus_name(card).empty()) return Error{ErrorCode::kInvalidArgument, "not a sound card index"};
  snd_mixer_t* raw = nullptr;
  if (const int err = snd_mixer_open(&raw, 0); err < 0) return alsa_error("cannot open a mixer", err);
  MixerPtr mixer(raw);
  const std::string name = "hw:" + card;
  if (const int err = snd_mixer_attach(mixer.get(), name.c_str()); err < 0) {
    return alsa_error("cannot reach the card's mixer", err);
  }
  if (const int err = snd_mixer_selem_register(mixer.get(), nullptr, nullptr); err < 0) {
    return alsa_error("cannot read the card's mixer", err);
  }
  if (const int err = snd_mixer_load(mixer.get()); err < 0) {
    return alsa_error("cannot read the card's mixer", err);
  }
  return mixer;
}

template <typename Has, typename Get>
std::vector<long> channel_values(snd_mixer_elem_t* elem, Has has, Get get) {
  std::vector<long> values;
  for (int c = 0; c <= SND_MIXER_SCHN_LAST && values.size() < kMaxMixerChannels; ++c) {
    const auto channel = static_cast<snd_mixer_selem_channel_id_t>(c);
    if (has(elem, channel) == 0) continue;
    long v = 0;
    if (get(elem, channel, v) < 0) return {};
    values.push_back(v);
  }
  return values;
}

int playback_switch(snd_mixer_elem_t* e, snd_mixer_selem_channel_id_t c, long& v) {
  int on = 0;
  const int err = snd_mixer_selem_get_playback_switch(e, c, &on);
  v = on;
  return err;
}
int capture_switch(snd_mixer_elem_t* e, snd_mixer_selem_channel_id_t c, long& v) {
  int on = 0;
  const int err = snd_mixer_selem_get_capture_switch(e, c, &on);
  v = on;
  return err;
}
int playback_volume(snd_mixer_elem_t* e, snd_mixer_selem_channel_id_t c, long& v) {
  return snd_mixer_selem_get_playback_volume(e, c, &v);
}
int capture_volume(snd_mixer_elem_t* e, snd_mixer_selem_channel_id_t c, long& v) {
  return snd_mixer_selem_get_capture_volume(e, c, &v);
}

MixerElement read_element(snd_mixer_elem_t* elem) {
  MixerElement e;
  e.name = snd_mixer_selem_get_name(elem);
  e.index = snd_mixer_selem_get_index(elem);
  if (snd_mixer_selem_has_playback_switch(elem) != 0) {
    e.playback_switch = channel_values(elem, snd_mixer_selem_has_playback_channel, playback_switch);
  }
  if (snd_mixer_selem_has_capture_switch(elem) != 0) {
    e.capture_switch = channel_values(elem, snd_mixer_selem_has_capture_channel, capture_switch);
  }
  // A "common" volume (a microphone boost, for one) is reached through the playback calls.
  if (snd_mixer_selem_has_playback_volume(elem) != 0 || snd_mixer_selem_has_common_volume(elem) != 0) {
    if (snd_mixer_selem_get_playback_volume_range(elem, &e.playback_min, &e.playback_max) >= 0) {
      e.playback_volume = channel_values(elem, snd_mixer_selem_has_playback_channel, playback_volume);
    }
  }
  if (snd_mixer_selem_has_capture_volume(elem) != 0 && snd_mixer_selem_has_common_volume(elem) == 0) {
    if (snd_mixer_selem_get_capture_volume_range(elem, &e.capture_min, &e.capture_max) >= 0) {
      e.capture_volume = channel_values(elem, snd_mixer_selem_has_capture_channel, capture_volume);
    }
  }
  if (snd_mixer_selem_is_enumerated(elem) != 0) {
    const int items = snd_mixer_selem_get_enum_items(elem);
    std::array<char, 64> name{};
    for (int i = 0; i < items && e.enum_items.size() < kMaxEnumItems; ++i) {
      if (snd_mixer_selem_get_enum_item_name(elem, static_cast<unsigned>(i), name.size(), name.data()) < 0) {
        e.enum_items.clear();
        break;
      }
      e.enum_items.emplace_back(name.data());
    }
    // An enumerated control is read as one value: every codec control of this kind has one.
    unsigned item = 0;
    if (!e.enum_items.empty() && snd_mixer_selem_get_enum_item(elem, SND_MIXER_SCHN_MONO, &item) >= 0) {
      e.enum_value.push_back(static_cast<long>(item));
    }
  }
  return e;
}

Status write_enum(snd_mixer_elem_t* elem, const MixerSetting& s) {
  const int items = snd_mixer_selem_get_enum_items(elem);
  const long value = s.values.front();
  if (items <= 0 || value < 0 || value >= items) {
    return Error{ErrorCode::kInvalidArgument, "the mixer control \"" + s.name + "\" has no such item"};
  }
  if (const int err = snd_mixer_selem_set_enum_item(elem, SND_MIXER_SCHN_MONO, static_cast<unsigned>(value));
      err < 0) {
    return alsa_error(("cannot set the mixer control \"" + s.name + "\"").c_str(), err);
  }
  return {};
}

// Sets one channel; `value` is clamped to what the control accepts.
int set_channel(snd_mixer_elem_t* elem, MixerControl control, snd_mixer_selem_channel_id_t channel,
                long value) {
  long lo = 0;
  long hi = 0;
  switch (control) {
    case MixerControl::kPlaybackSwitch:
      return snd_mixer_selem_set_playback_switch(elem, channel, value != 0 ? 1 : 0);
    case MixerControl::kCaptureSwitch:
      return snd_mixer_selem_set_capture_switch(elem, channel, value != 0 ? 1 : 0);
    case MixerControl::kPlaybackVolume:
      if (const int err = snd_mixer_selem_get_playback_volume_range(elem, &lo, &hi); err < 0) return err;
      return snd_mixer_selem_set_playback_volume(elem, channel, std::clamp(value, lo, std::max(lo, hi)));
    case MixerControl::kEnum:
      return -EINVAL;  // write_enum() sets these
    case MixerControl::kCaptureVolume:
      break;
  }
  if (const int err = snd_mixer_selem_get_capture_volume_range(elem, &lo, &hi); err < 0) return err;
  return snd_mixer_selem_set_capture_volume(elem, channel, std::clamp(value, lo, std::max(lo, hi)));
}

bool has_control(snd_mixer_elem_t* elem, MixerControl control) {
  switch (control) {
    case MixerControl::kPlaybackSwitch:
      return snd_mixer_selem_has_playback_switch(elem) != 0;
    case MixerControl::kCaptureSwitch:
      return snd_mixer_selem_has_capture_switch(elem) != 0;
    case MixerControl::kPlaybackVolume:
      return snd_mixer_selem_has_playback_volume(elem) != 0 || snd_mixer_selem_has_common_volume(elem) != 0;
    case MixerControl::kEnum:
      return snd_mixer_selem_is_enumerated(elem) != 0;
    case MixerControl::kCaptureVolume:
      break;
  }
  return snd_mixer_selem_has_capture_volume(elem) != 0;
}

Status write_setting(snd_mixer_elem_t* elem, const MixerSetting& s) {
  if (s.control == MixerControl::kEnum) return write_enum(elem, s);
  const bool capture = s.control == MixerControl::kCaptureSwitch || s.control == MixerControl::kCaptureVolume;
  std::size_t i = 0;
  for (int c = 0; c <= SND_MIXER_SCHN_LAST; ++c) {
    const auto channel = static_cast<snd_mixer_selem_channel_id_t>(c);
    const int present = capture ? snd_mixer_selem_has_capture_channel(elem, channel)
                                : snd_mixer_selem_has_playback_channel(elem, channel);
    if (present == 0) continue;
    // Fewer recorded values than channels: the last one stands for the rest.
    const long value = s.values[std::min(i, s.values.size() - 1)];
    ++i;
    if (const int err = set_channel(elem, s.control, channel, value); err < 0) {
      return alsa_error(("cannot set the mixer control \"" + s.name + "\"").c_str(), err);
    }
  }
  return {};
}

}  // namespace

bool card_mixer_available() noexcept { return true; }

Result<std::vector<MixerElement>> read_card_mixer(const std::string& card) {
  auto mixer = open_mixer(card);
  if (!mixer) return mixer.error();
  std::vector<MixerElement> elements;
  for (auto* elem = snd_mixer_first_elem(mixer->get()); elem != nullptr; elem = snd_mixer_elem_next(elem)) {
    if (snd_mixer_selem_is_active(elem) == 0) continue;
    elements.push_back(read_element(elem));
  }
  return elements;
}

Status write_card_mixer(const std::string& card, const std::vector<MixerSetting>& settings) {
  auto mixer = open_mixer(card);
  if (!mixer) return mixer.error();
  Status first;
  for (const auto& s : settings) {
    if (s.values.empty()) continue;
    for (auto* elem = snd_mixer_first_elem(mixer->get()); elem != nullptr; elem = snd_mixer_elem_next(elem)) {
      if (s.name != snd_mixer_selem_get_name(elem) || s.index != snd_mixer_selem_get_index(elem)) continue;
      if (!has_control(elem, s.control)) continue;
      // Carry on after a failure: the other controls are still worth setting.
      if (auto st = write_setting(elem, s); !st && first) first = st;
    }
  }
  return first;
}

}  // namespace huysync::backends::linux_ownership
