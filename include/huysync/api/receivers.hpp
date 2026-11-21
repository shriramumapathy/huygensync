// Receivers (P25): AirPlay (shairport-sync) and Spotify Connect (librespot or spotifyd), installed by the
// owner as their own system packages and run by them as user services. They play into the "HuygenSync"
// sink, which the daemon already captures, so nothing new sits in the audio path and the daemon never
// starts them. What the daemon knows about each: whether it is installed, set up to play into the sink,
// running (it is on the session bus), and what it plays (its MPRIS metadata).
//   ReceiverMonitor  the interface (backends/mpris on Linux; a fake in tests). May block briefly: it is
//                    asked only when a client asks.
//   receiver_states  pure: what the monitor found, for each receiver HuygenSync knows.
// Thread-safety: ReceiverMonitor implementations say; receiver_states is pure.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "huysync/api/protocol.hpp"

namespace huysync::api {

struct ReceiverState {
  std::string id;       // "airplay", "spotify"
  std::string name;     // "AirPlay", "Spotify Connect"
  std::string program;  // which one was found ("shairport-sync", "librespot", "spotifyd"), or ""
  bool installed = false;
  std::optional<bool> routed;  // its config names the HuygenSync sink; nothing when it cannot be read
  bool running = false;
  bool playing = false;
  std::string artist;
  std::string title;
};

// What a monitor sees, before it is sorted into receivers.
struct ReceiverFacts {
  std::vector<std::string> installed;          // program names found on this computer
  std::map<std::string, std::string> configs;  // program -> its config text, when readable
  struct Player {
    std::string bus_name;  // org.mpris.MediaPlayer2.<...>
    std::string status;    // Playing | Paused | Stopped
    std::string artist;
    std::string title;
  };
  std::vector<Player> players;
};

std::vector<ReceiverState> receiver_states(const ReceiverFacts& facts);
Json to_json(const ReceiverState& r);

class ReceiverMonitor {
 public:
  virtual ~ReceiverMonitor() = default;
  virtual std::vector<ReceiverState> receivers() = 0;
};

}  // namespace huysync::api
