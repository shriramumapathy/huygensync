// huysyncd command-line options. Parsing is a pure function so it can be tested.
#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "huysync/util/result.hpp"

namespace huysync::daemon {

struct Options {
  std::string backend = "auto";  // auto | pipewire | alsa | fake
  std::string socket;            // default: <runtime dir>/huysync.sock
  std::filesystem::path config_dir;
  std::filesystem::path state_dir;
  int fake_devices = 3;
  bool bluetooth = true;
  bool realtime = true;
  bool http = false;   // web UI (phase 11); overrides the config file when given
  int http_port = -1;  // -1: from config
  std::filesystem::path webui_dir;
  std::string log_level = "info";
  bool help = false;
  bool version = false;
};

Result<Options> parse_options(std::span<const std::string_view> args);
std::string usage();

}  // namespace huysync::daemon
