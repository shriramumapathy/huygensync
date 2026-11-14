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
constexpr long kMaxValue = 1'000'000;    // far beyond any mixer control's range

constexpr std::array<std::pair<MixerControl, std::string_view>, 4> kTags{{
    {MixerControl::kPlaybackSwitch, "ps"},
    {MixerControl::kCaptureSwitch, "cs"},
    {MixerControl::kPlaybackVolume, "pv"},
    {MixerControl::kCaptureVolume, "cv"},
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
