#include "options.hpp"

#include <algorithm>
#include <charconv>

namespace huysync::daemon {

std::string usage() {
  return "usage: huysyncd [options]\n"
         "  --backend auto|owned|fake|wasapi    owned: the daemon takes the sound cards and Bluetooth "
         "speakers\n"
         "                                      from the desktop and gives them back when it stops;\n"
         "                                      fake: simulated speakers; auto: owned if built in (default)\n"
         "  --no-takeover                       owned backend, but leave the desktop's audio as it is\n"
         "  --release                           give back whatever a killed daemon still holds, then exit\n"
         "  --headphones                        whether each sound card can play headphones as an output of\n"
         "                                      their own (read-only; used by "
         "setup_independent_headphones.sh)\n"
         "  --capture-device NAME               ALSA device for line-in and calibration (default "
         "\"default\")\n"
         "  --socket PATH                       control socket (default $XDG_RUNTIME_DIR/huysync.sock)\n"
         "  --config-dir DIR                    config directory (default $XDG_CONFIG_HOME/huysync)\n"
         "  --state-dir DIR                     state directory (default $XDG_STATE_HOME/huysync)\n"
         "  --fake-devices N                    simulated outputs for --backend fake (1..16, default 3)\n"
         "  --fake-pick FILE                    the file --backend fake's file chooser picks (tests)\n"
         "  --no-bluetooth                      do not connect to BlueZ\n"
         "  --no-realtime                       do not request real-time priority\n"
         "  --wasapi-exclusive                  Windows: open outputs in exclusive mode where allowed\n"
         "  --http [PORT]                       serve the web UI on 127.0.0.1 (0 or no PORT: pick one)\n"
         "  --remote [PORT]                     also serve it to paired phones on the local network\n"
         "                                      (default port 7480; implies --http)\n"
         "  --remote-bind ADDRESS               where the phone remote listens (default 0.0.0.0; tests\n"
         "                                      use 127.0.0.1)\n"
         "  --webui-dir DIR                     web UI files (default: installed location)\n"
         "  --log-level debug|info|warn|error   (default info)\n"
         "  --version, --help\n";
}

Result<Options> parse_options(std::span<const std::string_view> args) {
  Options o;
  auto value = [&](std::size_t& i, std::string_view flag) -> Result<std::string_view> {
    if (i + 1 >= args.size()) return Error{ErrorCode::kInvalidArgument, std::string(flag) + " needs a value"};
    return args[++i];
  };
  for (std::size_t i = 0; i < args.size(); ++i) {
    const auto a = args[i];
    if (a == "--help" || a == "-h") {
      o.help = true;
    } else if (a == "--version") {
      o.version = true;
    } else if (a == "--backend") {
      auto v = value(i, a);
      if (!v) return v.error();
      if (*v != "auto" && *v != "owned" && *v != "fake" && *v != "wasapi") {
        return Error{ErrorCode::kInvalidArgument, "unknown backend '" + std::string(*v) + "'"};
      }
      o.backend = *v;
    } else if (a == "--socket") {
      auto v = value(i, a);
      if (!v) return v.error();
      if (v->empty() || v->size() > 100)
        return Error{ErrorCode::kInvalidArgument, "--socket path is empty or too long"};
      o.socket = *v;
    } else if (a == "--config-dir" || a == "--state-dir" || a == "--webui-dir") {
      auto v = value(i, a);
      if (!v) return v.error();
      (a == "--config-dir"  ? o.config_dir
       : a == "--state-dir" ? o.state_dir
                            : o.webui_dir) = std::filesystem::path(*v);
    } else if (a == "--fake-devices") {
      auto v = value(i, a);
      if (!v) return v.error();
      int n = 0;
      const auto [p, ec] = std::from_chars(v->data(), v->data() + v->size(), n);
      if (ec != std::errc{} || p != v->data() + v->size() || n < 1 || n > 16) {
        return Error{ErrorCode::kOutOfRange, "--fake-devices must be 1..16"};
      }
      o.fake_devices = n;
    } else if (a == "--fake-pick") {
      auto v = value(i, a);
      if (!v) return v.error();
      if (v->empty() || v->size() > 4096)
        return Error{ErrorCode::kInvalidArgument, "--fake-pick needs a path"};
      o.fake_pick = *v;
    } else if (a == "--capture-device") {
      auto v = value(i, a);
      if (!v) return v.error();
      // An ALSA PCM name: letters, digits and the punctuation ALSA names use; nothing a config could abuse.
      const bool ok = !v->empty() && v->size() <= 64 && std::all_of(v->begin(), v->end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ':' ||
               c == ',' || c == '_' || c == '-' || c == '.' || c == '=';
      });
      if (!ok) return Error{ErrorCode::kInvalidArgument, "--capture-device is not an ALSA device name"};
      o.capture_device = *v;
    } else if (a == "--no-takeover") {
      o.takeover = false;
    } else if (a == "--release") {
      o.release_only = true;
    } else if (a == "--headphones") {
      o.headphones_report = true;
    } else if (a == "--no-bluetooth") {
      o.bluetooth = false;
    } else if (a == "--wasapi-exclusive") {
      o.wasapi_exclusive = true;
    } else if (a == "--no-realtime") {
      o.realtime = false;
    } else if (a == "--http") {
      o.http = true;
      o.http_port = 0;
      if (i + 1 < args.size() && !args[i + 1].starts_with("--")) {
        const auto v = args[++i];
        int port = 0;
        const auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), port);
        if (ec != std::errc{} || p != v.data() + v.size() || port < 0 || port > 65535) {
          return Error{ErrorCode::kOutOfRange, "--http port must be 0..65535"};
        }
        o.http_port = port;
      }
    } else if (a == "--remote") {
      o.remote = true;
      o.http = true;
      if (o.http_port < 0) o.http_port = 0;
      if (i + 1 < args.size() && !args[i + 1].starts_with("--")) {
        const auto v = args[++i];
        int port = 0;
        const auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), port);
        if (ec != std::errc{} || p != v.data() + v.size() || port < 1 || port > 65535) {
          return Error{ErrorCode::kOutOfRange, "--remote port must be 1..65535"};
        }
        o.remote_port = port;
      }
    } else if (a == "--remote-bind") {
      auto v = value(i, a);
      if (!v) return v.error();
      o.remote_bind = std::string(*v);
    } else if (a == "--log-level") {
      auto v = value(i, a);
      if (!v) return v.error();
      if (*v != "debug" && *v != "info" && *v != "warn" && *v != "error") {
        return Error{ErrorCode::kInvalidArgument, "unknown log level"};
      }
      o.log_level = *v;
    } else {
      return Error{ErrorCode::kInvalidArgument, "unknown option '" + std::string(a) + "'"};
    }
  }
  return o;
}

}  // namespace huysync::daemon
