#include "huysync/api/shortcuts.hpp"

#include <array>

namespace huysync::api {
namespace {

// What the web UI and the terminal UI keep for themselves: section numbers, and in the terminal the
// navigation, volume, mute and solo, the command line and quitting.
constexpr std::string_view kWebReserved = "123456789";
constexpr std::string_view kTuiReserved = "123456789qjkhl[]ms0:?gaArxpcdtfvCS";

constexpr std::array<ShortcutAction, 9> kActions{{
    {"night", "Night mode on or off", "n", "n"},
    {"loudness", "Even out loudness on or off", "u", "u"},
    {"sleep", "Sleep timer: the next step", "z", "z"},
    {"dialogue", "Clearer dialogue on or off", "D", "D"},
    {"mono", "Mono on or off", "M", "M"},
    {"volume_up", "Volume up", "=", ""},
    {"volume_down", "Volume down", "-", ""},
    {"next_scene", "Next scene", ".", ""},
    {"previous_scene", "Previous scene", ",", ""},
}};

const ShortcutAction* find(std::string_view id) {
  for (const auto& a : kActions) {
    if (a.id == id) return &a;
  }
  return nullptr;
}

std::string_view default_key(const ShortcutAction& a, ShortcutUi ui) {
  return ui == ShortcutUi::kWeb ? a.web : a.tui;
}

}  // namespace

std::string_view to_string(ShortcutUi u) noexcept { return u == ShortcutUi::kWeb ? "web" : "tui"; }

std::optional<ShortcutUi> shortcut_ui_from_string(std::string_view s) noexcept {
  if (s == "web") return ShortcutUi::kWeb;
  if (s == "tui") return ShortcutUi::kTui;
  return std::nullopt;
}

std::span<const ShortcutAction> shortcut_actions() noexcept { return kActions; }

bool valid_shortcut_key(ShortcutUi ui, std::string_view key) noexcept {
  if (key.size() != 1 || key[0] <= ' ' || key[0] > '~') return false;
  const std::string_view reserved = ui == ShortcutUi::kWeb ? kWebReserved : kTuiReserved;
  return reserved.find(key[0]) == std::string_view::npos;
}

std::string ShortcutTable::key(ShortcutUi ui, std::string_view action) const {
  const auto* a = find(action);
  if (a == nullptr || default_key(*a, ui).empty()) return {};
  const auto& over = ui == ShortcutUi::kWeb ? web_ : tui_;
  const auto it = over.find(std::string(action));
  return it == over.end() ? std::string(default_key(*a, ui)) : it->second;
}

std::optional<std::string> ShortcutTable::action_for(ShortcutUi ui, std::string_view k) const {
  for (const auto& a : kActions) {
    if (!k.empty() && key(ui, a.id) == k) return std::string(a.id);
  }
  return std::nullopt;
}

Status ShortcutTable::set(ShortcutUi ui, std::string_view action, std::string_view k) {
  const auto* a = find(action);
  if (a == nullptr || default_key(*a, ui).empty())
    return Error{ErrorCode::kNotFound,
                 "no action \"" + std::string(action) + "\" in the " + std::string(to_string(ui)) + " UI"};
  if (!valid_shortcut_key(ui, k))
    return Error{ErrorCode::kInvalidArgument, "\"" + std::string(k) + "\" cannot be a shortcut here"};
  if (const auto other = action_for(ui, k); other && *other != action)
    return Error{ErrorCode::kAlreadyExists, "\"" + std::string(k) + "\" is already " + *other};
  auto& over = ui == ShortcutUi::kWeb ? web_ : tui_;
  if (k == default_key(*a, ui)) {
    over.erase(std::string(action));
  } else {
    over[std::string(action)] = std::string(k);
  }
  return ok_status();
}

void ShortcutTable::reset(std::optional<ShortcutUi> ui) {
  if (!ui || *ui == ShortcutUi::kWeb) web_.clear();
  if (!ui || *ui == ShortcutUi::kTui) tui_.clear();
}

std::map<std::string, std::string> ShortcutTable::to_flat() const {
  std::map<std::string, std::string> out;
  for (const auto& a : kActions) {
    for (const auto ui : {ShortcutUi::kWeb, ShortcutUi::kTui}) {
      if (!default_key(a, ui).empty())
        out[std::string(to_string(ui)) + "_" + std::string(a.id)] = key(ui, a.id);
    }
  }
  return out;
}

void ShortcutTable::from_flat(const std::map<std::string, std::string>& flat) {
  reset(std::nullopt);
  // Defaults first, then each stored key that can be taken; a clash keeps the default.
  for (const auto& [name, k] : flat) {
    const auto underscore = name.find('_');
    if (underscore == std::string::npos) continue;
    const auto ui = shortcut_ui_from_string(std::string_view(name).substr(0, underscore));
    if (ui) (void)set(*ui, std::string_view(name).substr(underscore + 1), k);
  }
}

}  // namespace huysync::api
