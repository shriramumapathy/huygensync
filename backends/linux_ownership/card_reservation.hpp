// CardReservations: holds sound cards through the org.freedesktop.ReserveDevice1 protocol, the one
// PipeWire, PulseAudio and JACK use to hand a card to each other. Reserving asks the current holder to let
// go; the desktop's sound server closes the card and reopens it by itself when our name disappears, which
// also happens when this process is killed. Nothing is written anywhere.
// One connection to the session bus and one thread that answers other programs' requests for the cards
// (always "no": the daemon keeps them until it releases).
// Thread-safety: all methods from any thread. Not real-time safe.
#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "huysync/util/result.hpp"

namespace huysync::backends::linux_ownership {

class CardReservations {
 public:
  virtual ~CardReservations() = default;
  virtual Status reserve(const std::string& card) = 0;
  // Gives the card back. Not holding it is not an error.
  virtual Status release(const std::string& card) = 0;
};

// `address` empty: the session bus. Tests pass the address of a private bus.
Result<std::unique_ptr<CardReservations>> connect_reservations(std::string_view address = {});

}  // namespace huysync::backends::linux_ownership
