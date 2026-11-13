// Pure parts of the Linux takeover: names, the one configuration file, and reading the card list. No bus,
// no thread; tested without a desktop.
//   SessionConfigFile: the single file the daemon writes outside its own directories. It tells WirePlumber
//   not to handle Bluetooth audio. It carries a marker line; a file of that name without the marker is
//   somebody else's and is never overwritten or deleted.
// Thread-safety: none needed; the platform serialises calls.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/config/filesystem.hpp"
#include "huysync/util/result.hpp"

namespace huysync::backends::linux_ownership {

inline constexpr std::string_view kConfigFileName = "90-huysync-takeover.conf";
inline constexpr std::string_view kConfigMarker =
    "# huysync-takeover: written by huysyncd, removed when it stops.";

std::string session_config_text();
bool is_our_session_config(std::string_view text) noexcept;

// org.freedesktop.ReserveDevice1 names for a card index. Empty if `card` is not a card index.
std::string reserve_bus_name(std::string_view card);
std::string reserve_object_path(std::string_view card);

// Card indices from the text of /proc/asound/cards.
std::vector<std::string> parse_card_list(std::string_view text);

// What to tell the user when systemd refuses to start or stop `unit`.
std::string explain_unit_error(std::string_view unit, std::string_view error_name, std::string_view message);

class SessionConfigFile {
 public:
  SessionConfigFile(config::FileSystem& fs, std::filesystem::path dir) : fs_(fs), dir_(std::move(dir)) {}
  // Writes the file. Fails with kAlreadyExists, changing nothing, if a file of that name is not ours.
  Status install();
  // Removes the file if it is ours. A missing file, or somebody else's, is left alone and is not an error.
  Status remove();
  [[nodiscard]] std::filesystem::path path() const { return dir_ / kConfigFileName; }

 private:
  config::FileSystem& fs_;
  std::filesystem::path dir_;
};

}  // namespace huysync::backends::linux_ownership
