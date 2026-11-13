#include "takeover_logic.hpp"

#include <algorithm>

namespace huysync::backends::linux_ownership {

namespace {
bool is_card_index(std::string_view s) noexcept {
  return !s.empty() && s.size() <= 3 &&
         std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; });
}
}  // namespace

std::string session_config_text() {
  std::string t(kConfigMarker);
  t += "\n"
       "# While HuygenSync runs it plays to Bluetooth speakers itself, so the desktop's session manager\n"
       "# must not hold them. Deleting this file and restarting WirePlumber undoes it:\n"
       "#   systemctl --user restart wireplumber\n"
       "wireplumber.profiles = {\n"
       "  main = {\n"
       "    monitor.bluez = disabled\n"
       "    monitor.bluez-midi = disabled\n"
       "  }\n"
       "}\n";
  return t;
}

bool is_our_session_config(std::string_view text) noexcept { return text.starts_with(kConfigMarker); }

std::string reserve_bus_name(std::string_view card) {
  if (!is_card_index(card)) return {};
  return "org.freedesktop.ReserveDevice1.Audio" + std::string(card);
}

std::string reserve_object_path(std::string_view card) {
  if (!is_card_index(card)) return {};
  return "/org/freedesktop/ReserveDevice1/Audio" + std::string(card);
}

std::vector<std::string> parse_card_list(std::string_view text) {
  // " 0 [PCH            ]: HDA-Intel - HDA Intel PCH" followed by an indented description line.
  std::vector<std::string> cards;
  while (!text.empty()) {
    const auto eol = text.find('\n');
    std::string_view line = text.substr(0, eol);
    text = eol == std::string_view::npos ? std::string_view{} : text.substr(eol + 1);
    const auto bracket = line.find('[');
    if (bracket == std::string_view::npos) continue;
    std::string_view index = line.substr(0, bracket);
    while (!index.empty() && index.front() == ' ') index.remove_prefix(1);
    while (!index.empty() && index.back() == ' ') index.remove_suffix(1);
    if (!is_card_index(index)) continue;
    if (std::find(cards.begin(), cards.end(), index) == cards.end()) cards.emplace_back(index);
  }
  return cards;
}

std::string explain_unit_error(std::string_view unit, std::string_view error_name, std::string_view message) {
  std::string u(unit);
  if (error_name.find("AccessDenied") != std::string_view::npos ||
      error_name.find("InteractiveAuthorizationRequired") != std::string_view::npos ||
      error_name.find("NotAuthorized") != std::string_view::npos) {
    return "not allowed to control " + u +
           ": install the polkit rule 50-huysync-bluealsa.rules (see \"Bluetooth setup\" in the README)";
  }
  if (error_name.find("NoSuchUnit") != std::string_view::npos ||
      error_name.find("LoadFailed") != std::string_view::npos) {
    return u + " is not installed";
  }
  std::string m = "systemd could not control " + u;
  if (!message.empty()) m += ": " + std::string(message.substr(0, 200));
  return m;
}

Status SessionConfigFile::install() {
  const auto file = path();
  if (fs_.exists(file)) {
    const auto text = fs_.read(file);
    if (!text || !is_our_session_config(*text)) {
      return Error{ErrorCode::kAlreadyExists,
                   file.string() +
                       " exists and was not written by HuygenSync; move it away to let HuygenSync "
                       "take over Bluetooth speakers"};
    }
  }
  if (auto s = fs_.create_directories(dir_); !s) return s;
  // Written whole under another name first, so the session manager never reads half a file.
  auto tmp = file;
  tmp += ".tmp";
  if (auto s = fs_.write(tmp, session_config_text()); !s) return s;
  if (auto s = fs_.rename(tmp, file); !s) {
    (void)fs_.remove(tmp);
    return s;
  }
  return {};
}

Status SessionConfigFile::remove() {
  const auto file = path();
  if (!fs_.exists(file)) return {};
  const auto text = fs_.read(file);
  if (!text) return text.error();
  if (!is_our_session_config(*text)) return {};
  return fs_.remove(file);
}

}  // namespace huysync::backends::linux_ownership
