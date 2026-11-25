// Config: daemon defaults, stored as TOML with a versioned schema.
// Contract: parse() validates every value and rejects (not clamps) anything out of range; it migrates
// older schema versions; serialize() writes the current schema. Unknown keys are rejected so a typo is
// reported instead of silently ignored.
//
//   schema = 2
//   [engine]
//   latency_mode = "balanced"      # low | balanced | safe | custom
//   latency_ms = 300               # only with custom
//   resampler_quality = "balanced" # fast | balanced | best
//   [api]
//   socket = ""                    # empty: $XDG_RUNTIME_DIR/huysync.sock
//   http = false
//   http_port = 0                  # 0: pick a free port
//   remote = false                 # the phone remote: also listen on the local network (P10)
//   remote_port = 7480             # where phones reach it; fixed, so a paired phone finds it again
//   remote_tls = true              # HTTPS for phones, with this computer's own certificate authority
//   [controller]
//   kp = 1.0
//   ki = 0.05
//   [group]
//   kind = "speakers"              # speakers | earphones (earphones are never measured with test sweeps)
//   auto_calibrate = true          # measure the group when an unmeasured output joins it
//   auto_join = true               # an output the group had before joins again when it appears
//   self_heal = false              # check timing quietly while music plays (the microphone listens)
//   codec_policy = "fixed"         # fixed | auto (Bluetooth codecs chosen so the group fits the radio)
//   start_source = "loopback"      # loopback | capture | none: what the main zone plays when the daemon
//                                  # starts (loopback: whatever the desktop plays into HuygenSync)
//   battery_warn = 20              # percent: say so
//   battery_low = 10               # percent: say so again
//   battery_leave = 5              # percent: fade the speaker out of the group (0: never)
//   battery_rejoin = 30            # percent: one that left comes back, charged
//   [ownership]
//   jack_route = "auto"            # auto | speakers | headphones | both (a laptop's speakers and its
//                                  # headphone jack share one stream: auto lets plugged-in headphones
//                                  # take over from the speakers)
//   [shortcuts]                    # keys changed from their defaults (api/shortcuts.hpp)
//   web_night = "N"                # <web|tui>_<action> = one printable character
//   [names]                        # outputs the owner renamed (device.rename)
//   "bluealsa:AA:BB:CC:DD:EE:FF" = "Kitchen"
//
// Schema 1 (the first draft) had [audio] latency / quality and no [controller]; it is migrated.
// Thread-safety: value type. Not real-time safe.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "huysync/dsp/resampler.hpp"
#include "huysync/sync/schedule.hpp"
#include "huysync/util/result.hpp"

namespace huysync::config {

inline constexpr int kConfigSchema = 2;

struct Config {
  sync::LatencyMode latency_mode = sync::LatencyMode::kBalanced;
  double lipsync_trim_ms = 0.0;      // added to the delay players are told (a lip-sync check, or by eye)
  std::optional<double> latency_ms;  // custom mode only
  dsp::ResamplerQuality resampler_quality = dsp::ResamplerQuality::kBalanced;
  std::string socket_path;  // empty: default runtime path
  bool http_enabled = false;
  std::uint16_t http_port = 0;
  bool remote_enabled = false;
  std::uint16_t remote_port = 7480;
  bool remote_tls = true;
  // [mqtt] Home Assistant through a broker (P27), off by default. The password is not here: it is the
  // file mqtt-password next to this one, which must be readable by its owner only.
  bool mqtt_enabled = false;
  std::string mqtt_host;
  std::uint16_t mqtt_port = 1883;
  std::string mqtt_user;
  std::string mqtt_node = "huysync";
  std::string mqtt_prefix = "homeassistant";
  double controller_kp = 1.0;
  double controller_ki = 0.05;
  std::string group_kind = "speakers";
  bool auto_calibrate = true;
  bool auto_join = true;
  bool self_heal = false;
  std::string codec_policy = "fixed";
  std::string start_source = "loopback";
  int battery_warn = 20;
  int battery_low = 10;
  int battery_leave = 5;
  int battery_rejoin = 30;
  std::string jack_route = "auto";
  std::map<std::string, std::string> shortcuts;  // checked for shape here; for meaning by the API
  std::map<std::string, std::string> names;      // output id -> the name the owner gave it
  bool operator==(const Config&) const = default;
};

Result<Config> parse_config(std::string_view toml_text);
std::string serialize_config(const Config& c);
Status validate(const Config& c);

}  // namespace huysync::config
