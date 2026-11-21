// Keyboard shortcuts: named actions with a key in each interface that has them (the web UI, which is also
// the Windows app and the phone remote, and the terminal UI). The daemon keeps the table so every window of
// an interface uses the same keys; a key may be changed, and two actions of one interface never share a key.
// Keys the interfaces use for themselves (sections, navigation, quitting, the command line) cannot be taken.
// Stored in the config file's [shortcuts] section as "web_<action>" and "tui_<action>".
// Thread-safety: none; the control thread owns it. Not real-time safe.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "huysync/util/result.hpp"

namespace huysync::api {

enum class ShortcutUi : std::uint8_t { kWeb, kTui };
std::string_view to_string(ShortcutUi u) noexcept;
std::optional<ShortcutUi> shortcut_ui_from_string(std::string_view s) noexcept;

struct ShortcutAction {
  std::string_view id;
  std::string_view label;
  std::string_view web;  // the default key; empty: not in that interface
  std::string_view tui;
};

std::span<const ShortcutAction> shortcut_actions() noexcept;

// One printable ASCII character other than a space, and not one the interface keeps for itself.
bool valid_shortcut_key(ShortcutUi ui, std::string_view key) noexcept;

class ShortcutTable {
 public:
  // The key of `action` in `ui`; empty when the action is not in that interface or unknown.
  [[nodiscard]] std::string key(ShortcutUi ui, std::string_view action) const;
  // The action `key` runs in `ui`, if any.
  [[nodiscard]] std::optional<std::string> action_for(ShortcutUi ui, std::string_view key) const;
  // kNotFound for an unknown action or one not in `ui`; kInvalidArgument for a key that cannot be used;
  // kAlreadyExists, naming the other action, when another action of `ui` has the key.
  Status set(ShortcutUi ui, std::string_view action, std::string_view key);
  void reset(std::optional<ShortcutUi> ui);

  // Every action of both interfaces, flat: {"web_night": "n", ...}, as the config file keeps them.
  [[nodiscard]] std::map<std::string, std::string> to_flat() const;
  // Takes what is valid from a stored table; the rest stays at the defaults.
  void from_flat(const std::map<std::string, std::string>& flat);

 private:
  std::map<std::string, std::string> web_;  // overrides only
  std::map<std::string, std::string> tui_;
};

}  // namespace huysync::api
