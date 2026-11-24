// DeviceOwnership: taking exclusive control of the audio outputs, and giving them back.
// Contract:
//   - take_over() makes the outputs the daemon's own (no sound server between it and the devices) and
//     release() returns the desktop to how it was. Both are idempotent.
//   - Every change is recorded durably before it is made, so release() also restores after a crash or a
//     kill: a new object over the same state finds the record and undoes it.
//   - A part that cannot be taken over (a card another program will not let go, Bluetooth audio not
//     installed) is left exactly as it was and listed in OwnershipStatus::problems with what to do about it.
//   - The jack route says where a card that drives both built-in speakers and a headphone jack from one
//     stream sends its sound. It is kept while released and applied to every card held, now and at the
//     next take_over(); release() puts the card's own settings back whatever the route.
// Thread-safety: all methods are safe from any thread; take_over() and release() may block for seconds.
// Not real-time safe.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/util/result.hpp"

namespace huysync::device {

enum class OwnershipState : std::uint8_t { kReleased, kOwned };
std::string_view to_string(OwnershipState s) noexcept;

// Built-in speakers and headphone jack of one card: they share one stream, so they cannot play different
// things, only be switched. kAuto: the headphones take over from the speakers while plugged in.
enum class JackRoute : std::uint8_t { kAuto, kSpeakers, kHeadphones, kBoth };
std::string_view to_string(JackRoute r) noexcept;
std::optional<JackRoute> jack_route_from_string(std::string_view s) noexcept;

// Whether a sound card can play headphones as an output of their own (its jack on a DAC of its own):
// "ready" (it does now), "needs_setup" (it can, after a one-time system change the owner makes:
// scripts/setup_independent_headphones.sh) or "not_possible" (the jack shares the speakers' only DAC).
struct HeadphoneCard {
  std::string card;  // card index
  std::string split;
  friend bool operator==(const HeadphoneCard&, const HeadphoneCard&) = default;
};

struct OwnershipStatus {
  OwnershipState state = OwnershipState::kReleased;
  std::vector<std::string> held;      // what the daemon holds now, for people to read
  std::vector<std::string> problems;  // what could not be taken over or given back, and what to do
  JackRoute jack_route = JackRoute::kAuto;
  std::vector<HeadphoneCard> headphones;  // per sound card, as found by the last survey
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
  // Fails if a card held now could not be switched; the route is kept either way.
  virtual Status set_jack_route(JackRoute route) = 0;
};

}  // namespace huysync::device
