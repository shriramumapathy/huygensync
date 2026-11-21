// Pure HTTP/1.1 and WebSocket (RFC 6455) pieces for the web UI transport, testable without sockets:
// request-head parsing with strict limits, the WebSocket accept key (SHA-1 + base64), frame encoding and
// incremental decoding, and the origin check.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/util/result.hpp"

namespace huysync::webui {

inline constexpr std::size_t kMaxHeadBytes = 16 * 1024;
inline constexpr std::size_t kMaxStreamBacklog =
    256 * 1024;  // a guest speaker's unsent audio, at most (about 1.3 s)
inline constexpr std::size_t kMaxBodyBytes = 1 << 20;

struct HttpRequest {
  std::string method;
  std::string path;                            // without the query
  std::string query;                           // after '?', raw
  std::map<std::string, std::string> headers;  // names lower-cased
  std::size_t head_bytes = 0;                  // bytes of the head including the blank line
  [[nodiscard]] std::string header(std::string_view name) const;
};

// Parses a complete request head; nullopt (with no error) if it is not complete yet.
Result<std::optional<HttpRequest>> parse_request_head(std::string_view buffer);
std::optional<std::string> query_param(std::string_view query, std::string_view name);

std::array<std::uint8_t, 20> sha1(std::string_view data);
std::string base64(std::span<const std::uint8_t> data);
std::string websocket_accept(std::string_view key);

// True if `origin` is exactly http://127.0.0.1:PORT or http://localhost:PORT.
bool origin_allowed(std::string_view origin, std::uint16_t port);

enum class WsOpcode : std::uint8_t {
  kContinuation = 0,
  kText = 1,
  kBinary = 2,
  kClose = 8,
  kPing = 9,
  kPong = 10
};

std::string ws_frame(WsOpcode op, std::string_view payload);  // server frames are never masked

struct WsMessage {
  WsOpcode opcode;
  std::string payload;
};

// Incremental decoder for client frames: must be masked; reassembles fragmented text messages.
class WsDecoder {
 public:
  // Consumes from `buffer` (erasing what it used) and returns complete messages; errors close the socket.
  Result<std::vector<WsMessage>> feed(std::string& buffer);
  // Binary messages are refused unless this connection carries a phone's microphone (P22).
  void accept_binary() noexcept { binary_ = true; }

 private:
  std::string partial_;
  bool in_fragment_ = false;
  bool binary_ = false;
  WsOpcode partial_op_ = WsOpcode::kText;
};

}  // namespace huysync::webui
