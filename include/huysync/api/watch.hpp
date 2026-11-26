// Watch's boundaries: where a video's file is served from, the TVs on the network that can show it, and one
// TV once chosen. The picture plays there (or in HuygenSync's own player on a screen of this computer, which
// needs none of these); the sound plays on the group.
//
// Every call that reaches a TV answers through a callback, from the backend's own thread, never the caller's
// (the API posts it back to the control thread); a TV that does not answer within 2 s is reported as an
// error. Implementations: backends/http (MediaServer), backends/upnp (DLNA), backends/cast (Google Cast);
// fakes in backends/fake. Not real-time safe.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "huysync/api/media.hpp"
#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

// The opened video's file over plain HTTP, under a random token: on 127.0.0.1 for this computer's player,
// and on the home network only while a TV needs it. One file at a time; publishing another withdraws it.
class MediaServer {
 public:
  struct Link {
    std::string local_url;  // http://127.0.0.1:PORT/media/TOKEN
    std::string lan_url;    // http://192.168.x.y:PORT/media/TOKEN while shared with the network; else empty
  };
  virtual ~MediaServer() = default;
  virtual Result<Link> publish(const std::string& path) = 0;
  // Also serve it on the address the network reaches `peer` from (a TV's address).
  virtual Result<Link> share_with(const std::string& peer) = 0;
  virtual void withdraw() = 0;
  // http://127.0.0.1:PORT, fixed while the daemon runs: the web page's media-src allows it.
  [[nodiscard]] virtual std::string local_origin() const = 0;
};

// What a TV says about where it is in the video.
struct TvPosition {
  bool playing = false;
  double media_s = 0.0;     // the position it reports
  double resolution_s = 0;  // how coarse that report is: 1 for DLNA's whole seconds, ~0 for Cast
  TimePoint at{};           // when it was asked (the reply's mid-point)
};

using Done = std::function<void(Status)>;

// One TV, connected. Calls may overlap; each answers once.
class VideoTarget {
 public:
  virtual ~VideoTarget() = default;
  // Loads the video at `url` from `start_s`, with the TV's own sound muted, and plays it.
  virtual void load(const std::string& url, const MediaInfo& info, double start_s, Done done) = 0;
  virtual void play(Done done) = 0;
  virtual void pause(Done done) = 0;
  virtual void seek(double media_s, Done done) = 0;
  virtual void stop(Done done) = 0;
  virtual void position(std::function<void(Result<TvPosition>)> done) = 0;
};

struct FoundTv {
  std::string id;    // stable for the device: "dlna:uuid:...", "cast:<id>"
  std::string name;  // what the TV calls itself
  std::string kind;  // "dlna" | "cast"
  std::string host;  // its address on the network
};

// Finds TVs of one kind on the home network and connects to one.
class TvFinder {
 public:
  virtual ~TvFinder() = default;
  // Starts a search (a few seconds); found() fills as answers come.
  virtual void search() = 0;
  [[nodiscard]] virtual std::vector<FoundTv> found() const = 0;
  virtual Result<std::unique_ptr<VideoTarget>> connect(const FoundTv& tv) = 0;
};

}  // namespace huysync::api
