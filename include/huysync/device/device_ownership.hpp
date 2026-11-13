// DeviceOwnership: taking exclusive control of the audio outputs, and giving them back.
// Contract:
//   - take_over() makes the outputs the daemon's own (no sound server between it and the devices) and
//     release() returns the desktop to how it was. Both are idempotent.
//   - Every change is recorded durably before it is made, so release() also restores after a crash or a
//     kill: a new object over the same state finds the record and undoes it.
//   - A part that cannot be taken over (a card another program will not let go, Bluetooth audio not
//     installed) is left exactly as it was and listed in OwnershipStatus::problems with what to do about it.
// Thread-safety: all methods are safe from any thread; take_over() and release() may block for seconds.
// Not real-time safe.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/util/result.hpp"

namespace huysync::device {

enum class OwnershipState : std::uint8_t { kReleased, kOwned };
std::string_view to_string(OwnershipState s) noexcept;

struct OwnershipStatus {
  OwnershipState state = OwnershipState::kReleased;
  std::vector<std::string> held;      // what the daemon holds now, for people to read
  std::vector<std::string> problems;  // what could not be taken over or given back, and what to do
};

class DeviceOwnership {
 public:
  virtual ~DeviceOwnership() = default;
  // Fails only when nothing can be recorded or surveyed; a part that fails is reported in status().
  virtual Status take_over() = 0;
  // Undoes everything recorded, newest first. Fails if something could not be undone; that part stays
  // recorded, so a later release() tries again.
  virtual Status release() = 0;
  [[nodiscard]] virtual OwnershipStatus status() = 0;
};

}  // namespace huysync::device
