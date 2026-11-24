#include "ownership.hpp"

#include "huysync/config/paths.hpp"
#include "huysync/ownership/journal.hpp"
#include "huysync/util/system_clock.hpp"

#include "fake/fake_takeover.hpp"
#include "fake/memory_store.hpp"
#include "posix/instance_lock.hpp"
#include "posix/posix_filesystem.hpp"
#if defined(HUYSYNC_HAVE_OWNERSHIP_BACKEND)
#include "linux_ownership/hda_logic.hpp"
#include "linux_ownership/linux_takeover.hpp"
#endif
#include <cstdio>
#if defined(HUYSYNC_HAVE_BLUEZ_BACKEND)
#include "bluez/bluez_manager.hpp"
#endif

namespace huysync::daemon {

OwnershipParts make_simulated_ownership() {
  OwnershipParts parts;
  parts.memory = std::make_unique<backends::fake::MemoryStore>();
  parts.platform = std::make_unique<backends::fake::FakeTakeoverPlatform>();
  parts.coordinator = std::make_unique<ownership::OwnershipCoordinator>(*parts.platform, *parts.memory);
  return parts;
}

OwnershipParts make_desktop_ownership([[maybe_unused]] config::FileSystem& fs,
                                      [[maybe_unused]] config::Store& state,
                                      [[maybe_unused]] device::BluetoothManager* bluetooth,
                                      [[maybe_unused]] util::Clock& clock) {
  OwnershipParts parts;
#if defined(HUYSYNC_HAVE_OWNERSHIP_BACKEND)
  // The session manager reads its drop-in files from the user's config home, wherever ours was moved to.
  const auto paths = config::make_xdg_paths(config::process_environment());
  if (!paths) return parts;
  backends::linux_ownership::LinuxTakeoverConfig c;
  c.fs = &fs;
  c.clock = &clock;
  c.bluetooth = bluetooth;
  c.session_config_dir = (*paths)->config_dir().parent_path() / "wireplumber" / "wireplumber.conf.d";
  parts.platform = backends::linux_ownership::make_takeover_platform(std::move(c));
  parts.coordinator = std::make_unique<ownership::OwnershipCoordinator>(*parts.platform, state);
#endif
  return parts;
}

void log_ownership(Logger& log, device::DeviceOwnership& ownership, const char* what) {
  const auto st = ownership.status();
  std::string held;
  for (const auto& h : st.held) held += (held.empty() ? "" : "; ") + h;
  log.log(Level::kInfo, what, {{"state", std::string(device::to_string(st.state))}, {"held", held}});
  for (const auto& problem : st.problems) log.log(Level::kWarn, "ownership", {{"problem", problem}});
}

Directories resolve_directories(const Options& o) {
  const auto paths = config::make_xdg_paths(config::process_environment());
  Directories d;
  d.config = !o.config_dir.empty() ? o.config_dir : paths ? (*paths)->config_dir() : std::filesystem::path();
  d.state = !o.state_dir.empty() ? o.state_dir : paths ? (*paths)->state_dir() : std::filesystem::path();
  d.runtime = paths ? (*paths)->runtime_dir() : d.state;
  return d;
}

int headphones_report() {
#if defined(HUYSYNC_HAVE_OWNERSHIP_BACKEND)
  namespace lo = backends::linux_ownership;
  const auto fs = backends::posix::make_posix_filesystem();
  const std::filesystem::path asound = "/proc/asound";
  for (const auto& c : lo::scan_codecs(*fs, asound))
    std::printf("codec %s %s %s\n", c.card.c_str(), c.address.c_str(), c.can_split ? "can_split" : "cannot");
  for (const auto& [card, split] : lo::scan_cards(*fs, asound))
    std::printf("card %s %s\n", card.c_str(), std::string(lo::to_string(split)).c_str());
  return 0;
#else
  std::fputs("huysyncd: this build has no sound-card support\n", stderr);
  return 1;
#endif
}

int release_only(const Options& o, Logger& log) {
  const Directories dirs = resolve_directories(o);
  if (dirs.state.empty()) {
    log.log(Level::kError, "cannot work out the state directory");
    return 1;
  }
  const auto fs = backends::posix::make_posix_filesystem();
  config::FileStore state(*fs, dirs.state);
  {
    // Look before touching anything: with no record there is nothing to give back and no bus to open.
    ownership::Journal journal(state);
    if (auto s = journal.load(); !s) {
      log.log(Level::kError, "the takeover record is unreadable and was moved aside",
              {{"error", s.error().describe()}});
      return 1;
    }
    if (journal.empty()) {
      log.log(Level::kInfo, "nothing to release");
      return 0;
    }
  }
  // A running daemon gives back what it took when it stops; undoing its record under it would not.
  const auto instance = backends::posix::InstanceLock::acquire(dirs.state);
  if (!instance) {
    log.log(Level::kError, "nothing was released", {{"error", instance.error().describe()}});
    return 1;
  }
  util::SystemClock clock;
  std::unique_ptr<device::BluetoothManager> bluetooth;
#if defined(HUYSYNC_HAVE_BLUEZ_BACKEND)
  if (o.bluetooth) {
    if (auto bt = backends::bluez::connect_bluez()) bluetooth = std::move(bt).value();
  }
#endif
  OwnershipParts parts = make_desktop_ownership(*fs, state, bluetooth.get(), clock);
  if (!parts.coordinator) {
    log.log(Level::kError, "a takeover record exists but this build cannot undo it");
    return 1;
  }
  const auto s = parts.coordinator->release();
  log_ownership(log, *parts.coordinator, s ? "released" : "release incomplete");
  if (!s) log.log(Level::kError, "could not give everything back", {{"error", s.error().describe()}});
  return s ? 0 : 1;
}

}  // namespace huysync::daemon
