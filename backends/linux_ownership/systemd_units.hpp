// SystemdUnits: start, stop and restart one unit through systemd's D-Bus API and wait for the job to
// finish, on the user manager (the desktop's session manager) or the system manager (BlueALSA).
// Each call opens its own connection and closes it; nothing is kept between calls.
// Thread-safety: stateless apart from the injected clock; safe from any thread. Not real-time safe.
#pragma once

#include <string>
#include <string_view>

#include "huysync/util/clock.hpp"
#include "huysync/util/result.hpp"

namespace huysync::backends::linux_ownership {

enum class Manager : std::uint8_t { kUser, kSystem };

class SystemdUnits {
 public:
  SystemdUnits(Manager manager, util::Clock& clock) : manager_(manager), clock_(clock) {}

  Status start(const std::string& unit) { return run("StartUnit", unit); }
  Status stop(const std::string& unit) { return run("StopUnit", unit); }
  Status restart(const std::string& unit) { return run("RestartUnit", unit); }
  // The unit file exists (enabled or not).
  [[nodiscard]] bool installed(const std::string& unit);
  [[nodiscard]] bool active(const std::string& unit);
  // Some connection owns `name` on this manager's bus.
  [[nodiscard]] bool name_has_owner(const std::string& name);

 private:
  Status run(const char* method, const std::string& unit);
  Manager manager_;
  util::Clock& clock_;
};

}  // namespace huysync::backends::linux_ownership
