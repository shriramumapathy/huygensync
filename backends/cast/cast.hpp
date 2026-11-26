// Google Cast receivers (Chromecast, Google TV, Android TV, TVs with Chromecast built in) for Watch: found
// by mDNS (_googlecast._tcp.local), driven over CASTV2 (TLS on port 8009) with the Default Media Receiver:
// LAUNCH, LOAD (the video's address on this computer), PLAY, PAUSE, SEEK, STOP, GET_STATUS, and the
// receiver's volume muted so only the picture plays there. Positions come to the millisecond.
// Thread-safety: the api interfaces from any thread; each TV's connection lives on one thread of its own,
// owned and joined by it. Not real-time safe. POSIX; IPv4.
#pragma once

#include <memory>
#include <string>

#include "huysync/api/watch.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::cast {

class CastFinder : public api::TvFinder {
 public:
  // Lists a receiver at this address (what an mDNS answer leads to; tests call it with a fake receiver).
  virtual void add_receiver(const std::string& name, const std::string& id, const std::string& ip,
                            int port) = 0;
};

std::unique_ptr<CastFinder> make_cast_finder(util::Clock& clock);

}  // namespace huysync::backends::cast
