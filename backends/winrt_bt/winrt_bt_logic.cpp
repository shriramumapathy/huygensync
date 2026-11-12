#include "winrt_bt_logic.hpp"

#include "huysync/device/bluetooth_manager.hpp"

namespace huysync::backends::winrt_bt {

std::optional<std::uint64_t> address_to_u64(std::string_view a) {
  if (!device::is_valid_bluetooth_address(a)) return std::nullopt;
  std::uint64_t v = 0;
  for (const char c : a) {
    if (c == ':') continue;
    const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c - 'A' + 10;
    v = (v << 4) | static_cast<std::uint64_t>(d);
  }
  return v;
}

std::string u64_to_address(std::uint64_t v) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  std::string s;
  for (int byte = 5; byte >= 0; --byte) {
    const auto b = static_cast<unsigned>((v >> (8 * byte)) & 0xFFU);
    s += kHex[b >> 4];
    s += kHex[b & 0xF];
    if (byte != 0) s += ':';
  }
  return s;
}

}  // namespace huysync::backends::winrt_bt
