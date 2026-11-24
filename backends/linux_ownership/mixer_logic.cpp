#include "mixer_logic.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <optional>

namespace huysync::backends::linux_ownership {

namespace {

constexpr std::array<std::string_view, 9> kOutputs{"Master", "Speaker",      "Headphone", "Headphones", "PCM",
                                                   "Front",  "Bass Speaker", "Line Out",  "Speaker+LO"};
constexpr std::array<std::string_view, 3> kMicrophones{"Capture", "Mic", "Internal Mic"};
constexpr double kMicrophoneGain = 0.6;  // of the control's range
constexpr double kSilentOutput = 0.1;    // an output volume at or below this part of its range is silent
constexpr double kHeadphoneLevel = 0.8;  // ... a silent headphone (or master) is raised to this part ...
constexpr double kLoudspeakerLevel =
    1.0;  // ... and a silent loudspeaker to the top: the group volume is ours
constexpr std::array<std::string_view, 4> kLoudspeakers{"Speaker", "Bass Speaker", "Line Out", "Speaker+LO"};
constexpr std::string_view kAutoMute = "Auto-Mute Mode";
constexpr std::string_view kIndependent = "Independent HP";
constexpr std::string_view kSpeaker = "Speaker";
constexpr std::string_view kHeadphone = "Headphone";
constexpr long kMaxValue = 1'000'000;  // far beyond any mixer control's range

constexpr std::array<std::pair<MixerControl, std::string_view>, 5> kTags{{
    {MixerControl::kPlaybackSwitch, "ps"},
    {MixerControl::kCaptureSwitch, "cs"},
    {MixerControl::kPlaybackVolume, "pv"},
    {MixerControl::kCaptureVolume, "cv"},
    {MixerControl::kEnum, "en"},
}};

template <std::size_t N>
bool one_of(std::string_view name, const std::array<std::string_view, N>& names) noexcept {
  return std::find(names.begin(), names.end(), name) != names.end();
}

bool is_boost(std::string_view name) noexcept { return name.ends_with("Boost"); }

bool is_plain_name(std::string_view name) noexcept {
  return !name.empty() && name.size() <= 64 && std::all_of(name.begin(), name.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' ||
           c == '-' || c == '_' || c == '.' || c == '+';
  });
}

const std::vector<long>& values_of(const MixerElement& e, MixerControl control) noexcept {
  switch (control) {
    case MixerControl::kPlaybackSwitch:
      return e.playback_switch;
    case MixerControl::kCaptureSwitch:
      return e.capture_switch;
    case MixerControl::kPlaybackVolume:
      return e.playback_volume;
    case MixerControl::kEnum:
      return e.enum_value;
    case MixerControl::kCaptureVolume:
      break;
  }
  return e.capture_volume;
}

// Adds "set every channel of this control to `value`", if the element has the control.
void want(std::vector<MixerSetting>& targets, const MixerElement& e, MixerControl control, long value) {
  const auto& now = values_of(e, control);
  if (now.empty() || now.size() > kMaxMixerChannels || targets.size() >= kMaxMixerSettings) return;
  targets.push_back({e.name, e.index, control, std::vector<long>(now.size(), value)});
}

// The index of the item that turns automatic muting on, if the element has one.
std::optional<long> auto_mute_on(const MixerElement& e) noexcept {
  for (std::size_t i = 0; i < e.enum_items.size(); ++i) {
    if (e.enum_items[i] != "Disabled") return static_cast<long>(i);
  }
  return std::nullopt;
}

std::optional<long> auto_mute_off(const MixerElement& e) noexcept {
  const auto it = std::find(e.enum_items.begin(), e.enum_items.end(), "Disabled");
  if (it == e.enum_items.end()) return std::nullopt;
  return static_cast<long>(it - e.enum_items.begin());
}

// The desktop often leaves an output it was not using at the bottom of its range (PipeWire turns the
// speakers right down while headphones are plugged in, and the headphones while they are not), so an
// output the daemon plays on separately would be silent.
bool silent_output(const MixerElement& e) noexcept {
  const double span = static_cast<double>(e.playback_max - e.playback_min);
  if (e.playback_volume.empty() || span <= 0.0) return false;
  const double floor = static_cast<double>(e.playback_min) + span * kSilentOutput;
  return std::all_of(e.playback_volume.begin(), e.playback_volume.end(),
                     [&](long v) { return static_cast<double>(v) <= floor; });
}

std::optional<long> parse_number(std::string_view s) noexcept {
  long v = 0;
  const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || end != s.data() + s.size() || v < -kMaxValue || v > kMaxValue) return std::nullopt;
  return v;
}

std::vector<std::string_view> split(std::string_view s, char sep) {
  std::vector<std::string_view> parts;
  for (;;) {
    const auto at = s.find(sep);
    parts.push_back(s.substr(0, at));
    if (at == std::string_view::npos) return parts;
    s.remove_prefix(at + 1);
  }
}

Result<MixerSetting> parse_setting(std::string_view entry) {
  const Error bad{ErrorCode::kCorrupt, "the recorded mixer settings are malformed"};
  const auto fields = split(entry, ':');
  if (fields.size() != 3 || !is_plain_name(fields[0])) return bad;
  const auto index = parse_number(fields[1]);
  if (!index || *index < 0 || *index > 255) return bad;
  const auto eq = fields[2].find('=');
  if (eq == std::string_view::npos) return bad;
  const auto tag = std::find_if(kTags.begin(), kTags.end(),
                                [&](const auto& t) { return t.second == fields[2].substr(0, eq); });
  if (tag == kTags.end()) return bad;
  MixerSetting s{std::string(fields[0]), static_cast<unsigned>(*index), tag->first, {}};
  for (const auto part : split(fields[2].substr(eq + 1), ',')) {
    const auto v = parse_number(part);
    if (!v || s.values.size() >= kMaxMixerChannels) return bad;
    s.values.push_back(*v);
  }
  return s;
}

}  // namespace

std::vector<MixerSetting> mixer_targets(const std::vector<MixerElement>& elements) {
  std::vector<MixerSetting> plan;
  for (const auto& e : elements) {
    if (!is_plain_name(e.name)) continue;
    if (is_boost(e.name)) {
      want(plan, e, MixerControl::kPlaybackVolume, e.playback_min);
      want(plan, e, MixerControl::kCaptureVolume, e.capture_min);
    } else if (one_of(e.name, kOutputs)) {
      want(plan, e, MixerControl::kPlaybackSwitch, 1);
      if (silent_output(e)) {
        const double span = static_cast<double>(e.playback_max - e.playback_min);
        const double level = one_of(e.name, kLoudspeakers) ? kLoudspeakerLevel : kHeadphoneLevel;
        want(plan, e, MixerControl::kPlaybackVolume, e.playback_min + std::lround(span * level));
      }
    } else if (e.name == kAutoMute || e.name == kIndependent) {
      // Recorded only; the jack route sets them. The present value is the target until then.
      if (!e.enum_value.empty() && auto_mute_on(e)) want(plan, e, MixerControl::kEnum, e.enum_value.front());
    } else if (one_of(e.name, kMicrophones)) {
      want(plan, e, MixerControl::kCaptureSwitch, 1);
      const double span = static_cast<double>(e.capture_max - e.capture_min);
      if (span > 0.0) {
        want(plan, e, MixerControl::kCaptureVolume, e.capture_min + std::lround(span * kMicrophoneGain));
      }
    }
  }
  return plan;
}

std::vector<MixerSetting> independent_targets(const std::vector<MixerElement>& elements) {
  const auto indep = std::find_if(elements.begin(), elements.end(), [](const MixerElement& e) {
    return e.name == kIndependent && e.index == 0 && !e.enum_value.empty();
  });
  if (indep == elements.end()) return {};
  const auto on = auto_mute_on(*indep);  // its first item that is not "Disabled"
  if (!on) return {};
  std::vector<MixerSetting> plan;
  want(plan, *indep, MixerControl::kEnum, *on);
  for (const auto& e : elements) {
    if (e.index != 0) continue;
    if (e.name == kSpeaker || e.name == kHeadphone) want(plan, e, MixerControl::kPlaybackSwitch, 1);
    if (e.name == kAutoMute && !e.enum_value.empty()) {
      if (const auto off = auto_mute_off(e)) want(plan, e, MixerControl::kEnum, *off);
    }
  }
  return plan;
}

std::vector<MixerSetting> jack_route_targets(const std::vector<MixerElement>& elements,
                                             device::JackRoute route) {
  using device::JackRoute;
  const bool speaker = route != JackRoute::kHeadphones;
  const bool headphone = route != JackRoute::kSpeakers;
  std::vector<MixerSetting> plan;
  bool any = false;
  for (const auto& e : elements) {
    if (e.index != 0) continue;
    if (e.name == kSpeaker) {
      want(plan, e, MixerControl::kPlaybackSwitch, speaker ? 1 : 0);
      any = true;
    } else if (e.name == kHeadphone) {
      want(plan, e, MixerControl::kPlaybackSwitch, headphone ? 1 : 0);
      any = true;
    }
  }
  if (!any) return {};
  for (const auto& e : elements) {
    if (e.name != kAutoMute || e.index != 0 || e.enum_value.empty()) continue;
    const auto item = route == JackRoute::kAuto ? auto_mute_on(e) : auto_mute_off(e);
    if (item && auto_mute_on(e)) want(plan, e, MixerControl::kEnum, *item);
  }
  return plan;
}

std::vector<MixerSetting> current_settings(const std::vector<MixerElement>& elements,
                                           const std::vector<MixerSetting>& targets) {
  std::vector<MixerSetting> now;
  for (const auto& p : targets) {
    const auto e = std::find_if(elements.begin(), elements.end(), [&](const MixerElement& x) {
      return x.name == p.name && x.index == p.index;
    });
    if (e == elements.end() || values_of(*e, p.control).empty()) continue;
    now.push_back({p.name, p.index, p.control, values_of(*e, p.control)});
  }
  return now;
}

std::string format_mixer_settings(const std::vector<MixerSetting>& settings, std::size_t max_size) {
  std::string text;
  for (const auto& s : settings) {
    if (!is_plain_name(s.name) || s.values.empty() || s.values.size() > kMaxMixerChannels) return {};
    const auto tag =
        std::find_if(kTags.begin(), kTags.end(), [&](const auto& t) { return t.first == s.control; });
    if (tag == kTags.end()) return {};
    if (!text.empty()) text += '|';
    text += s.name + ':' + std::to_string(s.index) + ':' + std::string(tag->second) + '=';
    for (std::size_t i = 0; i < s.values.size(); ++i) {
      if (s.values[i] < -kMaxValue || s.values[i] > kMaxValue) return {};
      text += (i == 0 ? "" : ",") + std::to_string(s.values[i]);
    }
  }
  if (settings.size() > kMaxMixerSettings || text.size() > max_size) return {};
  return text;
}

Result<std::vector<MixerSetting>> parse_mixer_settings(std::string_view text) {
  std::vector<MixerSetting> settings;
  if (text.empty()) return Error{ErrorCode::kCorrupt, "the recorded mixer settings are empty"};
  for (const auto entry : split(text, '|')) {
    if (settings.size() >= kMaxMixerSettings) {
      return Error{ErrorCode::kCorrupt, "the recorded mixer settings are too long"};
    }
    auto s = parse_setting(entry);
    if (!s) return s.error();
    settings.push_back(std::move(*s));
  }
  return settings;
}

}  // namespace huysync::backends::linux_ownership
