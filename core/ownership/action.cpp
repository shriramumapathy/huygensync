#include <algorithm>
#include <array>
#include <utility>

#include "huysync/device/bluetooth_manager.hpp"
#include "huysync/ownership/takeover_platform.hpp"

namespace huysync::ownership {

namespace {
constexpr std::array<std::pair<ActionKind, std::string_view>, 7> kNames{{
    {ActionKind::kReserveCard, "reserve_card"},
    {ActionKind::kRememberSpeaker, "remember_speaker"},
    {ActionKind::kDisableSessionBluetooth, "disable_session_bluetooth"},
    {ActionKind::kStartBluetoothAudio, "start_bluetooth_audio"},
    {ActionKind::kAttachSpeaker, "attach_speaker"},
    {ActionKind::kPrepareMixer, "prepare_mixer"},
    {ActionKind::kRedirectDefaultOutput, "redirect_default_output"},
}};

bool is_card_index(std::string_view s) noexcept {
  return !s.empty() && s.size() <= 3 &&
         std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// Letters, digits, space and the few marks a mixer record is written with: nothing that could be mistaken
// for anything but data.
bool is_plain_detail(std::string_view s) noexcept {
  constexpr std::string_view marks = " _.,:;|=+-";
  return !s.empty() && s.size() <= kMaxActionDetail && std::all_of(s.begin(), s.end(), [&](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           marks.find(c) != std::string_view::npos;
  });
}
// A Windows audio endpoint id ("{0.0.0.00000000}.{6c1b…}"): braces, dots, hyphens, hex and the few marks
// device paths use, nothing else.
bool is_endpoint_id(std::string_view s) noexcept {
  constexpr std::string_view marks = "{}.-_#&?\\";
  return !s.empty() && s.size() <= 256 && std::all_of(s.begin(), s.end(), [&](char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           marks.find(c) != std::string_view::npos;
  });
}
}  // namespace

std::string_view to_string(ActionKind k) noexcept {
  for (const auto& [kind, name] : kNames) {
    if (kind == k) return name;
  }
  return "unknown";
}

std::optional<ActionKind> action_kind_from_string(std::string_view s) noexcept {
  for (const auto& [kind, name] : kNames) {
    if (name == s) return kind;
  }
  return std::nullopt;
}

bool is_valid_action(const Action& a) noexcept {
  if (a.kind == ActionKind::kPrepareMixer) return is_card_index(a.target) && is_plain_detail(a.detail);
  if (a.kind == ActionKind::kRedirectDefaultOutput)
    return is_endpoint_id(a.target) && is_endpoint_id(a.detail) && a.target != a.detail;
  if (!a.detail.empty()) return false;
  switch (a.kind) {
    case ActionKind::kReserveCard:
      return is_card_index(a.target);
    case ActionKind::kPrepareMixer:
    case ActionKind::kRedirectDefaultOutput:
      return false;  // handled above
    case ActionKind::kRememberSpeaker:
    case ActionKind::kAttachSpeaker:
      return device::is_valid_bluetooth_address(a.target);
    case ActionKind::kDisableSessionBluetooth:
    case ActionKind::kStartBluetoothAudio:
      return a.target.empty();
  }
  return false;
}

std::string describe(const Action& a) {
  switch (a.kind) {
    case ActionKind::kReserveCard:
      return "sound card " + a.target;
    case ActionKind::kRememberSpeaker:
    case ActionKind::kAttachSpeaker:
      return "speaker " + a.target;
    case ActionKind::kDisableSessionBluetooth:
      return "Bluetooth audio (taken from the desktop)";
    case ActionKind::kStartBluetoothAudio:
      return "Bluetooth audio service";
    case ActionKind::kPrepareMixer:
      return "mixer of sound card " + a.target;
    case ActionKind::kRedirectDefaultOutput:
      return "the desktop's sound (its default output moved to a spare one)";
  }
  return "unknown";
}

}  // namespace huysync::ownership
