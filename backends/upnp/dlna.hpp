// DLNA / UPnP AV TVs for Watch: found by SSDP (M-SEARCH for MediaRenderer on 239.255.255.250:1900, then
// each one's description), driven by SOAP on its AVTransport service (SetAVTransportURI, Play, Pause,
// Seek, Stop, GetPositionInfo, GetTransportInfo) and muted on its RenderingControl service, so only the
// picture plays there. A TV reports its position in whole seconds; the API's TvFollower makes up for it.
// Thread-safety: the api interfaces from any thread. Each finder and each TV does its network work on one
// thread of its own, which it owns and joins. Not real-time safe. POSIX; IPv4.
#pragma once

#include <memory>
#include <string>

#include "huysync/api/watch.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::upnp {

class DlnaFinder : public api::TvFinder {
 public:
  // Reads the description at `location` and lists the renderer it describes (what an SSDP answer leads
  // to; tests call it with a fake renderer's address).
  virtual void add_location(const std::string& location) = 0;
};

// `clock`: the daemon's, for the time of each position report.
std::unique_ptr<DlnaFinder> make_dlna_finder(util::Clock& clock);

}  // namespace huysync::backends::upnp
