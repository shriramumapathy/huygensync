// Paths: where config, state (device database, profiles) and the runtime socket live.
//   Linux (XDG):  config $XDG_CONFIG_HOME/huysync (~/.config/huysync), system config /etc/huysync,
//                 state $XDG_STATE_HOME/huysync (~/.local/state/huysync), runtime $XDG_RUNTIME_DIR.
//   Windows:      config %AppData%\HuygenSync, system %ProgramData%\HuygenSync, state %LocalAppData%\...
// The environment is injected so tests never read the real one.
// Thread-safety: value types.
#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "huysync/util/result.hpp"

namespace huysync::config {

using EnvLookup = std::function<std::optional<std::string>(std::string_view)>;

class Paths {
 public:
  virtual ~Paths() = default;
  [[nodiscard]] virtual std::filesystem::path config_dir() const = 0;
  [[nodiscard]] virtual std::filesystem::path system_config_dir() const = 0;
  [[nodiscard]] virtual std::filesystem::path state_dir() const = 0;
  [[nodiscard]] virtual std::filesystem::path runtime_dir() const = 0;
};

// Fails if neither the XDG variables nor HOME are set.
Result<std::unique_ptr<Paths>> make_xdg_paths(const EnvLookup& env);
// UNTESTED on Windows: the logic is tested on Linux with a fake environment, never on Windows.
Result<std::unique_ptr<Paths>> make_windows_paths(const EnvLookup& env);
// Reads the real process environment (std::getenv).
EnvLookup process_environment();

}  // namespace huysync::config
