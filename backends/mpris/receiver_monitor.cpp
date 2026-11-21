#include "receiver_monitor.hpp"

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <systemd/sd-bus.h>

namespace huysync::backends::mpris {
namespace {

constexpr std::uint64_t kTimeoutUs = 200'000;
constexpr std::uintmax_t kMaxConfigBytes = 64 * 1024;
constexpr const char* kPrefix = "org.mpris.MediaPlayer2.";

struct Bus {
  sd_bus* p = nullptr;
  ~Bus() { sd_bus_flush_close_unref(p); }
};
struct Message {
  sd_bus_message* p = nullptr;
  ~Message() { sd_bus_message_unref(p); }
};
struct BusError {
  sd_bus_error e{};  // SD_BUS_ERROR_NULL is a C compound literal; all-zero is the same
  ~BusError() { sd_bus_error_free(&e); }
};

std::filesystem::path home() {
  const char* h = std::getenv("HOME");
  return h ? std::filesystem::path(h) : std::filesystem::path();
}

std::optional<std::string> read_small(const std::filesystem::path& p) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(p, ec);
  if (ec || size > kMaxConfigBytes) return std::nullopt;
  std::ifstream in(p);
  if (!in) return std::nullopt;
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

bool installed(const char* program) {
  std::error_code ec;
  for (const char* dir : {"/usr/bin", "/usr/local/bin", "/usr/sbin"}) {
    if (std::filesystem::exists(std::filesystem::path(dir) / program, ec)) return true;
  }
  return false;
}

// Where each program keeps the setting that names its output (the examples in packaging/receivers/).
std::vector<std::filesystem::path> config_paths(std::string_view program) {
  const auto h = home();
  if (program == "shairport-sync")
    return {h / ".config/shairport-sync/shairport-sync.conf", "/etc/shairport-sync.conf"};
  if (program == "spotifyd") return {h / ".config/spotifyd/spotifyd.conf", "/etc/spotifyd.conf"};
  if (program == "librespot") return {h / ".config/systemd/user/librespot.service"};
  return {};
}

std::string read_string_variant(sd_bus_message* m) {
  const char* s = nullptr;
  if (sd_bus_message_read(m, "s", &s) < 0 || !s) return {};
  return s;
}

// Metadata is a{sv}; xesam:title is a string, xesam:artist a list of strings.
void read_metadata(sd_bus_message* m, std::string& artist, std::string& title) {
  if (sd_bus_message_enter_container(m, SD_BUS_TYPE_ARRAY, "{sv}") < 0) return;
  while (sd_bus_message_enter_container(m, SD_BUS_TYPE_DICT_ENTRY, "sv") > 0) {
    const char* key = nullptr;
    if (sd_bus_message_read(m, "s", &key) < 0 || !key) return;
    char type = 0;
    const char* contents = nullptr;
    if (sd_bus_message_peek_type(m, &type, &contents) < 0 || !contents) return;
    const std::string_view k(key);
    const std::string_view c(contents);
    if (k == "xesam:title" && c == "s" && sd_bus_message_enter_container(m, SD_BUS_TYPE_VARIANT, "s") >= 0) {
      title = read_string_variant(m);
      (void)sd_bus_message_exit_container(m);
    } else if (k == "xesam:artist" && c == "as" &&
               sd_bus_message_enter_container(m, SD_BUS_TYPE_VARIANT, "as") >= 0) {
      if (sd_bus_message_enter_container(m, SD_BUS_TYPE_ARRAY, "s") >= 0) {
        const char* a = nullptr;
        while (sd_bus_message_read(m, "s", &a) > 0 && a) {
          if (!artist.empty()) artist += ", ";
          artist += a;
        }
        (void)sd_bus_message_exit_container(m);
      }
      (void)sd_bus_message_exit_container(m);
    } else {
      (void)sd_bus_message_skip(m, "v");
    }
    (void)sd_bus_message_exit_container(m);
  }
  (void)sd_bus_message_exit_container(m);
}

std::vector<api::ReceiverFacts::Player> players() {
  std::vector<api::ReceiverFacts::Player> out;
  Bus bus;
  if (sd_bus_open_user(&bus.p) < 0) return out;
  (void)sd_bus_set_method_call_timeout(bus.p, kTimeoutUs);
  Message names;
  BusError err;
  if (sd_bus_call_method(bus.p, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                         "ListNames", &err.e, &names.p, "") < 0)
    return out;
  char** list = nullptr;
  if (sd_bus_message_read_strv(names.p, &list) < 0 || !list) return out;
  std::vector<std::string> found;
  for (char** n = list; *n; ++n) {
    if (std::string_view(*n).starts_with(kPrefix) && found.size() < 32) found.emplace_back(*n);
    std::free(*n);  // NOLINT: sd-bus hands over malloc'd strings
  }
  std::free(static_cast<void*>(list));  // NOLINT
  for (const auto& name : found) {
    api::ReceiverFacts::Player p;
    p.bus_name = name;
    BusError e1;
    char* status = nullptr;
    if (sd_bus_get_property_string(bus.p, name.c_str(), "/org/mpris/MediaPlayer2",
                                   "org.mpris.MediaPlayer2.Player", "PlaybackStatus", &e1.e, &status) >= 0 &&
        status) {
      p.status = status;
      std::free(status);  // NOLINT
    }
    Message meta;
    BusError e2;
    if (sd_bus_get_property(bus.p, name.c_str(), "/org/mpris/MediaPlayer2", "org.mpris.MediaPlayer2.Player",
                            "Metadata", &e2.e, &meta.p, "a{sv}") >= 0)
      read_metadata(meta.p, p.artist, p.title);
    out.push_back(std::move(p));
  }
  return out;
}

class LinuxReceivers final : public api::ReceiverMonitor {
 public:
  std::vector<api::ReceiverState> receivers() override {
    api::ReceiverFacts f;
    for (const char* program : {"shairport-sync", "spotifyd", "librespot"}) {
      if (installed(program)) f.installed.emplace_back(program);
      for (const auto& p : config_paths(program)) {
        if (auto text = read_small(p)) {
          f.configs[program] = std::move(*text);
          break;
        }
      }
    }
    f.players = players();
    return api::receiver_states(f);
  }
};

}  // namespace

std::unique_ptr<api::ReceiverMonitor> make_receiver_monitor() { return std::make_unique<LinuxReceivers>(); }

}  // namespace huysync::backends::mpris
