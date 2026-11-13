// BlueALSA backend: every Bluetooth speaker is played through BlueALSA's raw "bluealsa" PCM type, not the
// predefined "bluealsa" PCM, which is a plug wrapper that converts silently (what v12 used). The ALSA
// backend does the rest; this builds a validated PCM definition and lists the connected speakers.
//   BlueAlsaProvider: one output per connected Bluetooth device known to the BluetoothManager, with the id
//                     "bluealsa:<address>". It follows the manager's change notifications.
// BlueALSA must be running and hold the speakers' A2DP transport (see DeviceOwnership); if it does not,
// open() fails with the ALSA error and nothing else happens.
// Thread-safety: as the ALSA backend; the provider is safe from any thread.
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "huysync/device/bluetooth_manager.hpp"
#include "huysync/device/output_device.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::bluealsa {

inline constexpr const char* kPcmName = "huysync_bluealsa";

// An ALSA configuration defining kPcmName as a raw bluealsa PCM for `address`. Only a validated
// address and a known profile ("a2dp" or "sco") are ever placed in it.
std::optional<std::string> raw_pcm_config(std::string_view address, std::string_view profile = "a2dp");

std::unique_ptr<device::OutputDevice> make_output(const device::BluetoothDevice& dev, util::Clock& clock);

// "bluealsa:<address>" <-> the address; anything that is not a well-formed address is rejected.
std::string make_device_id(std::string_view address);
std::optional<std::string> address_from_id(std::string_view id);
// What the provider lists for a Bluetooth device.
device::DeviceInfo device_info(const device::BluetoothDevice& dev);

// `bluetooth` must outlive the provider.
std::unique_ptr<device::DeviceProvider> make_provider(device::BluetoothManager& bluetooth,
                                                      util::Clock& clock);

}  // namespace huysync::backends::bluealsa
