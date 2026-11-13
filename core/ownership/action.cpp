#include <algorithm>
#include <array>
#include <utility>

#include "huysync/device/bluetooth_manager.hpp"
#include "huysync/device/device_ownership.hpp"
#include "huysync/ownership/takeover_platform.hpp"

namespace huysync::device {

std::string_view to_string(OwnershipState s) noexcept {
  return s == OwnershipState::kOwned ? "owned" : "released";
}

}  // namespace huysync::device

namespace huysync::ownership {

namespace {
constexpr std::array<std::pair<ActionKind, std::string_view>, 5> kNames{{
    {ActionKind::kReserveCard, "reserve_card"},
    {ActionKind::kRememberSpeaker, "remember_speaker"},
    {ActionKind::kDisableSessionBluetooth, "disable_session_bluetooth"},
    {ActionKind::kStartBluetoothAudio, "start_bluetooth_audio"},
    {ActionKind::kAttachSpeaker, "attach_speaker"},
}};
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
  switch (a.kind) {
    case ActionKind::kReserveCard:
      return !a.target.empty() && a.target.size() <= 3 &&
             std::all_of(a.target.begin(), a.target.end(), [](char c) { return c >= '0' && c <= '9'; });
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
  }
  return "unknown";
}

}  // namespace huysync::ownership
