// huysyncd command-line options. Parsing is a pure function so it can be tested.
#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "huysync/util/result.hpp"

namespace huysync::daemon {

struct Options {
  std::string backend = "auto";  // auto | owned | fake
  std::string socket;            // default: <runtime dir>/huysync.sock
  std::filesystem::path config_dir;
  std::filesystem::path state_dir;
  int fake_devices = 3;
  std::string fake_pick;  // --backend fake: the file its file chooser picks (empty: as if closed)
  bool bluetooth = true;
  bool takeover = true;                    // take the outputs from the desktop at start (owned backend)
  bool release_only = false;               // --release: undo a takeover left by a killed daemon, then exit
  bool headphones_report = false;          // --headphones: what each sound card's jack can do, then exit
  std::string capture_device = "default";  // ALSA PCM for line-in and the calibration microphone
  bool realtime = true;
  bool wasapi_exclusive = false;        // Windows: exclusive mode per output where allowed (W4, opt-in)
  bool http = false;                    // web UI (phase 11); overrides the config file when given
  int http_port = -1;                   // -1: from config
  bool remote = false;                  // the phone remote (P10); overrides the config file when given
  int remote_port = -1;                 // -1: from config
  std::string remote_bind = "0.0.0.0";  // tests keep it on 127.0.0.1
  std::filesystem::path webui_dir;
  std::string log_level = "info";
  bool help = false;
  bool version = false;
};

Result<Options> parse_options(std::span<const std::string_view> args);
std::string usage();

}  // namespace huysync::daemon
