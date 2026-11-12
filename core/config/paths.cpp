#include "huysync/config/paths.hpp"

#include <cstdlib>

namespace huysync::config {
namespace {

class FixedPaths final : public Paths {
 public:
  FixedPaths(std::filesystem::path c, std::filesystem::path sys, std::filesystem::path st,
             std::filesystem::path rt)
      : config_(std::move(c)), system_(std::move(sys)), state_(std::move(st)), runtime_(std::move(rt)) {}
  [[nodiscard]] std::filesystem::path config_dir() const override { return config_; }
  [[nodiscard]] std::filesystem::path system_config_dir() const override { return system_; }
  [[nodiscard]] std::filesystem::path state_dir() const override { return state_; }
  [[nodiscard]] std::filesystem::path runtime_dir() const override { return runtime_; }

 private:
  std::filesystem::path config_, system_, state_, runtime_;
};

// XDG says relative paths in these variables are invalid and must be ignored.
std::optional<std::filesystem::path> absolute_var(const EnvLookup& env, std::string_view name) {
  const auto v = env(name);
  if (!v || v->empty() || (*v)[0] != '/') return std::nullopt;
  return std::filesystem::path(*v);
}

}  // namespace

Result<std::unique_ptr<Paths>> make_xdg_paths(const EnvLookup& env) {
  const auto home = absolute_var(env, "HOME");
  const auto config_home = absolute_var(env, "XDG_CONFIG_HOME");
  const auto state_home = absolute_var(env, "XDG_STATE_HOME");
  if (!home && (!config_home || !state_home)) {
    return Error{ErrorCode::kUnavailable, "neither HOME nor XDG_CONFIG_HOME/XDG_STATE_HOME is set"};
  }
  const auto cfg = config_home.value_or(*home / ".config") / "huysync";
  const auto state = state_home.value_or(*home / ".local" / "state") / "huysync";
  // Without XDG_RUNTIME_DIR the state directory is a private fallback for the socket.
  const auto runtime = absolute_var(env, "XDG_RUNTIME_DIR").value_or(state);
  return std::unique_ptr<Paths>(std::make_unique<FixedPaths>(cfg, "/etc/huysync", state, runtime));
}

// UNTESTED on Windows: written on Linux, exercised only with a fake environment.
Result<std::unique_ptr<Paths>> make_windows_paths(const EnvLookup& env) {
  const auto app = env("APPDATA");
  const auto local = env("LOCALAPPDATA");
  const auto program = env("PROGRAMDATA");
  if (!app || !local) return Error{ErrorCode::kUnavailable, "APPDATA or LOCALAPPDATA is not set"};
  const std::filesystem::path state = std::filesystem::path(*local) / "HuygenSync";
  return std::unique_ptr<Paths>(std::make_unique<FixedPaths>(
      std::filesystem::path(*app) / "HuygenSync",
      std::filesystem::path(program.value_or("C:\\ProgramData")) / "HuygenSync", state, state));
}

EnvLookup process_environment() {
  return [](std::string_view name) -> std::optional<std::string> {
    const std::string key(name);
    const char* v = std::getenv(key.c_str());  // NOLINT(concurrency-mt-unsafe): read once at start-up
    if (v == nullptr) return std::nullopt;
    return std::string(v);
  };
}

}  // namespace huysync::config
