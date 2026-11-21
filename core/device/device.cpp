#include <cctype>

#include "huysync/device/bluetooth_manager.hpp"
#include "huysync/device/device_ownership.hpp"
#include "huysync/device/output_device.hpp"

namespace huysync::device {

std::string_view to_string(DeviceKind k) noexcept {
  switch (k) {
    case DeviceKind::kBluetooth:
      return "bluetooth";
    case DeviceKind::kBuiltin:
      return "builtin";
    case DeviceKind::kJack:
      return "jack";
    case DeviceKind::kHdmi:
      return "hdmi";
    case DeviceKind::kUsb:
      return "usb";
    case DeviceKind::kVirtual:
      return "virtual";
  }
  return "virtual";
}

std::string_view to_string(Codec c) noexcept {
  switch (c) {
    case Codec::kSbc:
      return "sbc";
    case Codec::kAac:
      return "aac";
    case Codec::kAptx:
      return "aptx";
    case Codec::kAptxHd:
      return "aptx_hd";
    case Codec::kLdac:
      return "ldac";
    case Codec::kOther:
      return "other";
  }
  return "other";
}

std::optional<Codec> codec_from_string(std::string_view name) noexcept {
  for (const auto c : {Codec::kSbc, Codec::kAac, Codec::kAptx, Codec::kAptxHd, Codec::kLdac}) {
    if (to_string(c) == name) return c;
  }
  return std::nullopt;
}

std::string_view to_string(BluetoothOp op) noexcept {
  switch (op) {
    case BluetoothOp::kScanStart:
      return "scan_start";
    case BluetoothOp::kScanStop:
      return "scan_stop";
    case BluetoothOp::kPair:
      return "pair";
    case BluetoothOp::kTrust:
      return "trust";
    case BluetoothOp::kConnect:
      return "connect";
    case BluetoothOp::kDisconnect:
      return "disconnect";
    case BluetoothOp::kRemove:
      return "remove";
    case BluetoothOp::kSelectCodec:
      return "select_codec";
  }
  return "unknown";
}

bool is_valid_bluetooth_address(std::string_view s) noexcept {
  if (s.size() != 17) return false;
  for (std::size_t i = 0; i < 17; ++i) {
    const char c = s[i];
    if (i % 3 == 2) {
      if (c != ':') return false;
    } else if (std::isxdigit(static_cast<unsigned char>(c)) == 0) {
      return false;
    }
  }
  return true;
}

std::string_view to_string(OwnershipState s) noexcept {
  return s == OwnershipState::kOwned ? "owned" : "released";
}

}  // namespace huysync::device
