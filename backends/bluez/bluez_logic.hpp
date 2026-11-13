// Pure BlueZ logic: object paths, and turning org.freedesktop.DBus.ObjectManager.GetManagedObjects into
// BluetoothDevice records (Device1 properties plus MediaTransport1.Delay, the A2DP delay report in units
// of 1/10 ms).
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/device/bluetooth_manager.hpp"

#include "dbus_value.hpp"

namespace huysync::backends::bluez {

// "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF" for a validated address; nullopt otherwise.
std::optional<std::string> device_path(std::string_view adapter_path, std::string_view address);
std::optional<std::string> address_from_path(std::string_view path);
// The first object implementing org.bluez.Adapter1.
std::optional<std::string> find_adapter(const DbusDict& managed_objects);
std::vector<device::BluetoothDevice> parse_devices(const DbusDict& managed_objects);
// True for the A2DP sink service class: the device plays audio.
bool is_audio_sink_uuid(std::string_view uuid) noexcept;
// MediaTransport1.Delay -> duration.
Duration delay_from_dbus(std::int64_t tenths_of_ms) noexcept;

}  // namespace huysync::backends::bluez
