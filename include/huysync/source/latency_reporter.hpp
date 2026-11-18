// LatencyReporter: told how long after a player hands audio to HuygenSync it comes out of the speakers,
// so the player can delay its picture by as much (lip-sync). The PipeWire backend reports it on the
// "HuygenSync" sink, where players already look; a small file in the runtime directory serves the mpv
// and VLC add-ons. Called on the API's control thread whenever the figure changes by a millisecond or more.
// Thread-safety: report() from one thread at a time. Not real-time safe.
#pragma once

#include "huysync/util/types.hpp"

namespace huysync::source {

class LatencyReporter {
 public:
  virtual ~LatencyReporter() = default;
  virtual void report(Duration latency) = 0;
};

}  // namespace huysync::source
