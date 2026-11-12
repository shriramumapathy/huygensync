// Portable logic for the WinRT Bluetooth backend (tested on Linux): Windows represents a Bluetooth
// address as a 48-bit integer; HuygenSync uses "AA:BB:CC:DD:EE:FF".
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace huysync::backends::winrt_bt {

std::optional<std::uint64_t> address_to_u64(std::string_view address);
std::string u64_to_address(std::uint64_t value);

}  // namespace huysync::backends::winrt_bt
