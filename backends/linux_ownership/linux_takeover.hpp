// The Linux TakeoverPlatform: sound cards through ReserveDevice1, Bluetooth by telling WirePlumber to let
// go of it (one marked file, then a restart of wireplumber.service through systemd) and starting BlueALSA
// (through systemd), speakers reconnected through the injected BluetoothManager, and the mixer of each held
// card through ALSA's mixer interface. Nothing is run through a shell. NOT VERIFIED: written without a
// desktop to try it on. The card reservation is tested against a private D-Bus daemon and the file handling
// against a temporary directory; the WirePlumber, systemd, speaker and mixer steps have never run.
// Thread-safety: the coordinator serialises calls. Not real-time safe.
#pragma once

#include <filesystem>
#include <memory>

#include "huysync/config/filesystem.hpp"
#include "huysync/device/bluetooth_manager.hpp"
#include "huysync/ownership/takeover_platform.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::linux_ownership {

struct LinuxTakeoverConfig {
  config::FileSystem* fs = nullptr;               // required
  util::Clock* clock = nullptr;                   // required
  device::BluetoothManager* bluetooth = nullptr;  // null: Bluetooth is not taken over
  std::filesystem::path session_config_dir;       // <config home>/wireplumber/wireplumber.conf.d
  std::filesystem::path card_list = "/proc/asound/cards";
};

// All pointers in `config` must outlive the platform.
std::unique_ptr<ownership::TakeoverPlatform> make_takeover_platform(LinuxTakeoverConfig config);

}  // namespace huysync::backends::linux_ownership
