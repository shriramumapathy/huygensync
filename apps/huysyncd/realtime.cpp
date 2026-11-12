#include "realtime.hpp"

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#if defined(HUYSYNC_HAVE_SDBUS)
#include <systemd/sd-bus.h>
#endif

namespace huysync::daemon {

std::string request_realtime(engine::ThreadRole role) {
  if (role == engine::ThreadRole::kSync || role == engine::ThreadRole::kSupervisor) return "normal priority";
  const std::uint32_t prio = role == engine::ThreadRole::kOutput ? 18 : 15;
#if defined(HUYSYNC_HAVE_SDBUS)
  // rtkit requires a bounded RLIMIT_RTTIME so a runaway thread cannot lock up the machine.
  rlimit rl{200000, 200000};
  setrlimit(RLIMIT_RTTIME, &rl);
  sd_bus* bus = nullptr;
  if (sd_bus_open_system(&bus) < 0) return "rtkit unavailable: no system bus";
  sd_bus_error err{};
  const auto tid = static_cast<std::uint64_t>(::syscall(SYS_gettid));
  const int r = sd_bus_call_method(bus, "org.freedesktop.RealtimeKit1", "/org/freedesktop/RealtimeKit1",
                                   "org.freedesktop.RealtimeKit1", "MakeThreadRealtime", &err, nullptr, "tu",
                                   tid, prio);
  std::string outcome = r >= 0 ? "granted priority " + std::to_string(prio)
                               : std::string("rtkit refused: ") + (err.message ? err.message : "unknown");
  sd_bus_error_free(&err);
  sd_bus_flush_close_unref(bus);
  return outcome;
#else
  (void)prio;
  return "rtkit support not built";
#endif
}

}  // namespace huysync::daemon
