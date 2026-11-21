// StreamEndpoint: what the web server's I/O thread sees of one guest phone playing the group's sound (P21):
// text messages from the browser in (clock pings, play reports), blocks of PCM out. The HTTP transport
// carries them over a WebSocket and knows nothing else about audio.
// Thread-safety: every method is called from the transport's one I/O thread. Not real-time safe.
#pragma once

#include <string>
#include <string_view>

namespace huysync::backends::webaudio {

class StreamEndpoint {
 public:
  virtual ~StreamEndpoint() = default;
  // A text message from the browser; `reply` gets what to send back (empty: nothing).
  virtual void on_text(std::string_view message, std::string& reply) = 0;
  // The next block of PCM to send as a binary message; false when there is none now.
  virtual bool next_block(std::string& payload) = 0;
  // The browser went away.
  virtual void closed() = 0;
};

}  // namespace huysync::backends::webaudio
