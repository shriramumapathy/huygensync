// Real-time priority for audio threads, requested from rtkit over D-Bus (desktop Linux), never assumed
// and never by running as root. Falls back to nothing, with one log line, when rtkit is absent or refuses.
#pragma once

#include <string>

#include "huysync/engine/engine.hpp"

namespace huysync::daemon {

// Requests SCHED_RR for the calling thread at a priority suited to its role. Returns a human-readable
// outcome ("granted priority 18", "rtkit unavailable: ...").
std::string request_realtime(engine::ThreadRole role);

}  // namespace huysync::daemon
