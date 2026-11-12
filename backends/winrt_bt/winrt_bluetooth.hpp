// UNTESTED: written on Linux, never compiled locally.
// WinRT Bluetooth manager: scan with a DeviceWatcher, pair and unpair through DeviceInformationPairing.
// Windows connects A2DP audio endpoints itself once a speaker is paired (it then appears as a WASAPI
// endpoint), so connect/disconnect report kUnsupported rather than pretending.
#pragma once

#include <memory>

#include "huysync/device/bluetooth_manager.hpp"

namespace huysync::backends::winrt_bt {

Result<std::unique_ptr<device::BluetoothManager>> make_manager();

}  // namespace huysync::backends::winrt_bt
