// HttpTransport: the web UI's transport (architecture section 12).
//   GET  /, /index.html, /app.js, /style.css   the static single-page app (a fixed allowlist)
//   GET  /api/ws?token=T                       WebSocket: one API client per connection
//   POST /api/rpc  (Authorization: Bearer T)   one request, one response
// Security: binds to 127.0.0.1 only (anything else is refused); the Host header must name it (DNS
// rebinding); a per-session random token guards every API path; a WebSocket's Origin must be this server
// (other web pages cannot drive the daemon); responses carry a strict Content-Security-Policy.
// The phone remote (P10, off unless remote_port is set) is a second listener for the local network: it
// accepts connections from private addresses only (10/8, 172.16/12, 192.168/16, 169.254/16, loopback),
// a Host naming one of this machine's private addresses, an Origin of that same host, and device tokens
// only (from pairing: POST /api/pair {"code","name"} -> {"token"}); the session token does not work
// there, and its clients are restricted() (api::restricted_method).
// With remote_tls set (P19) the phone listener speaks HTTPS: a connection that opens with a TLS handshake
// gets everything above; one that opens with plain HTTP gets only the setup page (the authority's
// certificate, an iOS profile and its fingerprint), never the API, the page or pairing.
// Thread-safety: as Transport. One I/O thread polls all connections.
#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "huysync/api/transport.hpp"

#include "http_parse.hpp"
#include "net/net.hpp"
#include "tls/tls.hpp"
#include "webaudio/stream_endpoint.hpp"

namespace huysync::webui {

// Who a device token belongs to (api::RemoteDevice): its id, name and scope.
struct DeviceGrant {
  std::string id;
  std::string name;
  std::string scope;  // "" a paired phone, "listener:<output id>", "speaker"
};

struct HttpConfig {
  std::string bind = "127.0.0.1";
  std::uint16_t port = 0;            // 0: pick a free port
  std::filesystem::path static_dir;  // empty: the built-in default location
  std::string token;                 // empty: generate a random one
  std::string media_origin;  // Watch's media server (http://127.0.0.1:PORT): the page may play from it
  // The phone remote's listener: absent, none. 0: pick a free port.
  std::optional<std::uint16_t> remote_port;
  std::string remote_bind = "0.0.0.0";  // tests bind 127.0.0.1
  // A pairing code and a device name for a device token, and whether a token is a paired device's.
  std::function<Result<std::string>(std::string_view code, std::string_view name)> pair;
  // The device a token belongs to, or nothing.
  std::function<std::optional<DeviceGrant>(std::string_view token)> authorise_device;
  // Changes when a device is revoked; open connections are then checked again (absent: never).
  std::function<std::uint64_t()> device_revision;
  // A guest speaker's browser connected to /api/stream (P21): where its audio comes from; nothing when no
  // more guests may play. Absent: no guest speakers.
  std::function<std::shared_ptr<backends::webaudio::StreamEndpoint>(const DeviceGrant&)> stream_attach;
  // A paired phone opened its microphone on /api/mic (P22): where its recording goes. Absent: no phone
  // microphones.
  std::function<std::shared_ptr<backends::webaudio::StreamEndpoint>(const DeviceGrant&)> mic_attach;
  // HTTPS on the phone listener; absent: plain HTTP as before.
  std::shared_ptr<backends::tls::TlsServer> remote_tls;
  std::string authority_pem;      // served on the setup page for phones to trust
  std::string authority_profile;  // the same, as an iOS configuration profile
  std::string authority_sha256;   // shown on the setup page, to compare with the computer's
};

// True for the addresses a phone on the same network may come from (host byte order).
bool lan_peer(std::uint32_t ipv4) noexcept;
// This machine's private IPv4 addresses, as dotted quads.
std::vector<std::string> private_addresses();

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
  // The phone remote's port (0: not listening) and the addresses phones may use, as "ip:port".
  [[nodiscard]] std::uint16_t remote_port() const noexcept { return remote_port_; }
  // The folder holds the built web UI (index.html and app.js), not, say, its sources.
  [[nodiscard]] bool serves_web_ui() const;
  [[nodiscard]] const std::filesystem::path& web_ui_dir() const noexcept { return config_.static_dir; }
  [[nodiscard]] std::vector<std::string> remote_hosts() const;
  [[nodiscard]] bool restricted(api::ClientId client) const override;
  [[nodiscard]] std::string scope(api::ClientId client) const override;

 private:
  enum class State { kHead, kBody, kWebSocket, kRpc, kStream, kClosing };
  struct Conn {
    backends::net::Socket fd;
    State state = State::kHead;
    std::string in;
    std::string out;
    std::optional<HttpRequest> request;
    std::size_t body_needed = 0;
    api::ClientId client = 0;  // for kWebSocket / kRpc
    WsDecoder ws;
    bool remote = false;       // came in on the phone remote's listener
    bool sniffed = false;      // the first byte told TLS from plain HTTP (phone listener with TLS only)
    DeviceGrant grant;         // the device's, once its token was accepted
    std::string device_token;  // kept on a remote WebSocket or stream, to check it again after a revoke
    std::shared_ptr<backends::webaudio::StreamEndpoint> stream;  // kStream: a guest speaker's audio
    std::unique_ptr<backends::tls::TlsSession> tls;
  };
  void loop(const std::stop_token& st);
  void accept_all(const backends::net::Socket& listener, bool remote);
  void handle_remote(Conn& c);
  void serve_setup(Conn& c, const std::string& host);
  void pair(Conn& c);
  void serve_static(Conn& c);
  bool on_readable(Conn& c);
  void handle_request(Conn& c);
  void respond(Conn& c, int status, std::string_view type, std::string_view body, bool close = true);
  void upgrade(Conn& c);
  void recheck_devices();                      // closes remote connections whose device was revoked
  [[nodiscard]] bool accept_upgrade(Conn& c);  // writes the 101 reply; false (and a 400) when it is not one
  [[nodiscard]] bool authorised(const HttpRequest& r) const;
  [[nodiscard]] std::string security_headers(const Conn& c) const;
  void wake() const noexcept;

  HttpConfig config_;
  std::uint16_t port_ = 0;
  api::TransportSink* sink_ = nullptr;
  backends::net::Socket listen_;
  backends::net::Socket remote_listen_;
  std::uint16_t remote_port_ = 0;
  std::vector<std::string> remote_hosts_;  // "ip:port" a phone may name
  mutable backends::net::Waker wake_;
  std::uint64_t seen_revision_ = 0;  // I/O thread only
  mutable std::mutex mutex_;         // guards conns_ and by_client_ (send() comes from other threads)
  std::map<backends::net::Handle, Conn> conns_;
  std::map<api::ClientId, backends::net::Handle> by_client_;
  // The clients that came in on the phone listener. Its own lock: restricted() is asked while the I/O
  // thread holds mutex_ (a one-shot request is handed to the API from inside the loop).
  mutable std::mutex remote_mutex_;
  std::map<api::ClientId, std::string> remote_clients_;  // with each one's scope
  api::ClientId next_client_ = 1;
  std::jthread thread_;
};

}  // namespace huysync::webui
