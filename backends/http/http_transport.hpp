// HttpTransport: the web UI's transport (architecture section 12).
//   GET  /, /index.html, /app.js, /style.css   the static single-page app (a fixed allowlist)
//   GET  /api/ws?token=T                       WebSocket: one API client per connection
//   POST /api/rpc  (Authorization: Bearer T)   one request, one response
// Security: binds to 127.0.0.1 only (anything else is refused); the Host header must name it (DNS
// rebinding); a per-session random token guards every API path; a WebSocket's Origin must be this server
// (other web pages cannot drive the daemon); responses carry a strict Content-Security-Policy.
// Thread-safety: as Transport. One I/O thread polls all connections.
#pragma once

#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "huysync/api/transport.hpp"

#include "http_parse.hpp"
#include "posix/unique_fd.hpp"

namespace huysync::webui {

struct HttpConfig {
  std::string bind = "127.0.0.1";
  std::uint16_t port = 0;            // 0: pick a free port
  std::filesystem::path static_dir;  // empty: the built-in default location
  std::string token;                 // empty: generate a random one
};

class HttpTransport final : public api::Transport {
 public:
  explicit HttpTransport(HttpConfig config);
  ~HttpTransport() override;
  HttpTransport(const HttpTransport&) = delete;
  HttpTransport& operator=(const HttpTransport&) = delete;

  Status start(api::TransportSink& sink) override;
  void stop() override;
  bool send(api::ClientId client, std::string message) override;
  void close(api::ClientId client) override;

  [[nodiscard]] std::uint16_t port() const noexcept { return port_; }
  [[nodiscard]] const std::string& token() const noexcept { return config_.token; }
  [[nodiscard]] const std::filesystem::path& static_dir() const noexcept { return config_.static_dir; }

 private:
  enum class State { kHead, kBody, kWebSocket, kRpc, kClosing };
  struct Conn {
    backends::posix::UniqueFd fd;
    State state = State::kHead;
    std::string in;
    std::string out;
    std::optional<HttpRequest> request;
    std::size_t body_needed = 0;
    api::ClientId client = 0;  // for kWebSocket / kRpc
    WsDecoder ws;
  };
  void loop(const std::stop_token& st);
  void accept_all();
  bool on_readable(Conn& c);
  void handle_request(Conn& c);
  void respond(Conn& c, int status, std::string_view type, std::string_view body, bool close = true);
  void upgrade(Conn& c);
  [[nodiscard]] bool authorised(const HttpRequest& r) const;
  [[nodiscard]] std::string security_headers() const;
  void wake() const noexcept;

  HttpConfig config_;
  std::uint16_t port_ = 0;
  api::TransportSink* sink_ = nullptr;
  backends::posix::UniqueFd listen_;
  backends::posix::UniqueFd wake_;
  std::mutex mutex_;  // guards conns_ and by_client_ (send() comes from other threads)
  std::map<int, Conn> conns_;
  std::map<api::ClientId, int> by_client_;
  api::ClientId next_client_ = 1;
  std::jthread thread_;
};

}  // namespace huysync::webui
