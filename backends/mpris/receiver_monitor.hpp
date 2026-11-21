// The Linux ReceiverMonitor (P25): programs found in the usual places, their config files read for the
// HuygenSync sink, and the MPRIS players on the session bus (sd-bus, a short timeout) for what plays.
// Read only: it never starts, stops or changes a receiver.
// Thread-safety: receivers() opens its own bus connection each time; safe from any one thread at a time.
#pragma once

#include <memory>

#include "huysync/api/receivers.hpp"

namespace huysync::backends::mpris {

std::unique_ptr<api::ReceiverMonitor> make_receiver_monitor();

}  // namespace huysync::backends::mpris
