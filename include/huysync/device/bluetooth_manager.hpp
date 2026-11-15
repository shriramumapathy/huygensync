// BluetoothManager: scan, pair, trust, connect and disconnect, and delay reports.
// Contract: every operation is asynchronous. request() returns at once with a job id; progress and the
// result arrive through the callback, possibly on another thread. A failed operation changes nothing.
// Thread-safety: implementations must accept calls from any thread. Not real-time safe.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/device/subscription.hpp"
#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::device {

struct BluetoothDevice {
  DeviceId address;  // "AA:BB:CC:DD:EE:FF"
  std::string name;
  bool paired = false;
  bool trusted = false;
  bool connected = false;
  std::optional<std::int16_t> rssi;
  std::optional<Duration> delay_report;  // AVDTP delay report, when the speaker sends one
  // Plays audio (advertises the A2DP sink service). Keyboards, mice and phones are not outputs and are
  // never reconnected by a takeover.
  bool audio_sink = true;
  std::optional<std::uint8_t> battery = std::nullopt;  // percent, from BlueZ Battery1, when it reports one
};

enum class BluetoothOp : std::uint8_t {
  kScanStart,
  kScanStop,
  kPair,
  kTrust,
  kConnect,
  kDisconnect,
  kRemove
};
std::string_view to_string(BluetoothOp op) noexcept;

struct BluetoothEvent {
  std::uint64_t job = 0;
  BluetoothOp op = BluetoothOp::kScanStart;
  DeviceId address;
  enum class Phase : std::uint8_t { kStarted, kProgress, kDone, kFailed } phase = Phase::kStarted;
  std::string message;
};

using BluetoothCallback = std::function<void(const BluetoothEvent&)>;

// True if `s` is a well-formed Bluetooth address (six hex pairs separated by colons). External input is
// validated with this before it reaches any backend (finding 1).
bool is_valid_bluetooth_address(std::string_view s) noexcept;

class BluetoothManager {
 public:
  virtual ~BluetoothManager() = default;
  [[nodiscard]] virtual std::vector<BluetoothDevice> devices() = 0;
  // Rejects malformed addresses with kInvalidArgument before doing anything.
  virtual Result<std::uint64_t> request(BluetoothOp op, const DeviceId& address, BluetoothCallback cb) = 0;
  virtual Subscription on_change(std::function<void()> cb) = 0;
};

}  // namespace huysync::device
