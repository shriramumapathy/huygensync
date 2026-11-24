// The daemon's ownership wiring: which platform takes the outputs from the desktop, and the stand-alone
// "--release" run that restores the desktop after a killed daemon.
#pragma once

#include <filesystem>
#include <memory>

#include "huysync/config/filesystem.hpp"
#include "huysync/config/store.hpp"
#include "huysync/device/bluetooth_manager.hpp"
#include "huysync/ownership/ownership_coordinator.hpp"
#include "huysync/util/clock.hpp"

#include "logger.hpp"
#include "options.hpp"

namespace huysync::daemon {

// Destroyed in reverse order: the coordinator first, then what it refers to.
struct OwnershipParts {
  std::unique_ptr<config::Store> memory;  // simulated backend only: its record never touches the disk
  std::unique_ptr<ownership::TakeoverPlatform> platform;
  std::unique_ptr<ownership::OwnershipCoordinator> coordinator;  // null: takeover is not built in
};

// A simulated desktop, for the fake backend.
OwnershipParts make_simulated_ownership();
// The real desktop. Everything passed in must outlive the result. `bluetooth` may be null.
OwnershipParts make_desktop_ownership(config::FileSystem& fs, config::Store& state,
                                      device::BluetoothManager* bluetooth, util::Clock& clock);

// Logs what the daemon holds and what it could not take or give back.
void log_ownership(Logger& log, device::DeviceOwnership& ownership, const char* what);

// Config and state directories from the options, else XDG. Empty paths if neither is known.
struct Directories {
  std::filesystem::path config;
  std::filesystem::path state;
  std::filesystem::path runtime;
};
Directories resolve_directories(const Options& o);

// --release: undo what a record in the state directory says is still taken. With no record it changes
// and contacts nothing. Returns the process exit code.
int release_only(const Options& o, Logger& log);

// --headphones: prints, for scripts, one line per HDA codec ("codec CARD ADDRESS can_split|cannot") and per
// card ("card CARD ready|needs_setup|not_possible"). Reads /proc/asound only. Returns the exit code.
int headphones_report();

}  // namespace huysync::daemon
