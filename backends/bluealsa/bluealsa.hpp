// BlueALSA backend (optional, for systems without PipeWire). Opens the raw "bluealsa" PCM type, not the
// predefined "bluealsa" PCM, which is a plug wrapper that converts silently (what v12 used). The ALSA
// backend does the rest; this only builds a validated PCM definition.
// Thread-safety: as the ALSA backend.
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

}  // namespace huysync::backends::bluealsa
