// BluezManager: BluetoothManager over BlueZ's D-Bus API (sd-bus). Replaces every bluetoothctl call
// (finding 1): addresses are validated and turned into object paths, never into shell strings.
// One event thread owns the bus connection; requests are queued to it and complete asynchronously through
// callbacks. Device lists are refreshed from GetManagedObjects whenever BlueZ signals a change.
// Thread-safety: all public methods from any thread; callbacks arrive on the event thread.
#pragma once

#include <memory>

#include "huysync/device/bluetooth_manager.hpp"

namespace huysync::backends::bluez {

// Connects to the system bus. Fails cleanly (kUnavailable) when there is no bus or no BlueZ.
Result<std::unique_ptr<device::BluetoothManager>> connect_bluez();

}  // namespace huysync::backends::bluez
