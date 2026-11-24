// OwnershipCoordinator: DeviceOwnership as an ordered, recorded, undoable list of platform actions.
// Takeover order: reserve each sound card; then, for Bluetooth, remember the connected speakers, make the
// desktop's session manager let go of Bluetooth audio, start our Bluetooth audio service, and reconnect
// the speakers so they attach to it; last, set the mixer of each card it holds (unmuted, usable microphone
// gain), keeping what it found there. Release is the record replayed backwards: the mixers are put back, the
// service stops, the session manager takes Bluetooth back, the speakers reconnect to it, the cards are given
// back. Contract:
//   - Every action is recorded (Journal) before it is applied, and its record is removed only after it
//     has been undone. A record left by a killed process is undone by the next take_over() or release().
//   - A card that cannot be reserved is skipped. If any Bluetooth step fails, the Bluetooth steps made so
//     far are undone and the rest of the takeover stands. Both are reported in status().problems.
// Thread-safety: safe from any thread; take_over() and release() are serialised and may block for seconds,
// status() never waits for them. Not real-time safe.
#pragma once

#include <mutex>

#include "huysync/device/device_ownership.hpp"
#include "huysync/ownership/journal.hpp"
#include "huysync/ownership/takeover_platform.hpp"

namespace huysync::ownership {

class OwnershipCoordinator final : public device::DeviceOwnership {
 public:
  // Both must outlive the coordinator. Nothing is read or changed until the first call.
  OwnershipCoordinator(TakeoverPlatform& platform, config::Store& state);

  Status take_over() override;
  Status release() override;
  [[nodiscard]] device::OwnershipStatus status() override;
  Status set_jack_route(device::JackRoute route) override;

  // True if a record exists (from this or an earlier process): there is something to release.
  Result<bool> has_record();

 private:
  Status ensure_loaded();
  Status release_locked(std::vector<std::string>& problems);
  // Records, then applies. On failure the action is undone and its record removed.
  Status step(const Action& action);
  // Switches every card whose mixer is prepared; a line in `problems` for each that failed.
  Status route_jacks(std::vector<std::string>& problems);
  void publish(std::vector<std::string> problems);

  TakeoverPlatform& platform_;
  Journal journal_;
  std::mutex work_mutex_;  // serialises take_over/release
  bool loaded_ = false;
  bool owned_ = false;  // this object took over (as opposed to a record inherited from a dead process)
  device::JackRoute route_ = device::JackRoute::kAuto;  // guarded by work_mutex_
  std::vector<device::HeadphoneCard> headphones_;       // from the last survey; guarded by work_mutex_
  std::mutex status_mutex_;
  device::OwnershipStatus status_;
};

}  // namespace huysync::ownership
