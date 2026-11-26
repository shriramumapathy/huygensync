#include "http_transport.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <random>
#include <vector>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include "huysync/api/protocol.hpp"

#ifndef HUYSYNC_WEBUI_DIR
#define HUYSYNC_WEBUI_DIR ""
#endif

namespace huysync::webui {
namespace {

std::string random_token() {
  std::random_device rd;  // a non-deterministic source; this token is a credential
  static constexpr char kHex[] = "0123456789abcdef";
  std::string t;
  for (int i = 0; i < 32; ++i) {
    const unsigned v = rd() & 0xFFU;
    t += kHex[v >> 4];
    t += kHex[v & 0xF];
  }
  return t;
}

bool equal_ct(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  unsigned char d = 0;
  for (std::size_t i = 0; i < a.size(); ++i) d = static_cast<unsigned char>(d | (a[i] ^ b[i]));
  return d == 0;
}

const char* reason(int status) {
  switch (status) {
    case 101:
      return "Switching Protocols";
    case 200:
      return "OK";
    case 400:
      return "Bad Request";
    case 401:
      return "Unauthorized";
    case 403:
      return "Forbidden";
    case 404:
      return "Not Found";
    case 405:
      return "Method Not Allowed";
    case 413:
      return "Payload Too Large";
    case 503:
      return "Service Unavailable";
    case 504:
      return "Gateway Timeout";
    default:
      return "Error";
  }
}

struct StaticFile {
  const char* file;
  const char* type;
};

const std::map<std::string_view, StaticFile>& static_files() {
  static const std::map<std::string_view, StaticFile> files{
      {"/", {"index.html", "text/html; charset=utf-8"}},
      {"/index.html", {"index.html", "text/html; charset=utf-8"}},
      // The manual, a page of the same bundle (it needs no session token to read).
      {"/manual", {"index.html", "text/html; charset=utf-8"}},
      {"/watch", {"index.html", "text/html; charset=utf-8"}},
      {"/app.js", {"app.js", "text/javascript; charset=utf-8"}},
      {"/style.css", {"style.css", "text/css; charset=utf-8"}},
      {"/favicon.svg", {"favicon.svg", "image/svg+xml"}},
      // The mark with its bobs in the colour of the sync level: the page shows the one that fits.
      {"/favicon-ok.svg", {"favicon-ok.svg", "image/svg+xml"}},
      {"/favicon-drift.svg", {"favicon-drift.svg", "image/svg+xml"}},
      {"/favicon-out.svg", {"favicon-out.svg", "image/svg+xml"}},
  };
  return files;
}

// One listening TCP socket on `bind`:`port`.
Result<backends::posix::UniqueFd> listen_on(const std::string& bind, std::uint16_t port,
                                            std::uint16_t& bound) {
  backends::posix::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  if (!fd.valid()) return Error{ErrorCode::kIo, "socket failed"};
  const int one = 1;
  ::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (::inet_pton(AF_INET, bind.c_str(), &addr.sin_addr) != 1)
    return Error{ErrorCode::kInvalidArgument, "bad address " + bind};
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
      ::listen(fd.get(), 16) != 0) {
    return Error{ErrorCode::kIo,
                 "cannot listen on " + bind + ":" + std::to_string(port) + ": " + std::strerror(errno)};
  }
  socklen_t len = sizeof(addr);
  ::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&addr), &len);
  bound = ntohs(addr.sin_port);
  return fd;
}

}  // namespace

bool lan_peer(std::uint32_t a) noexcept {
  return (a >> 24) == 10 || (a >> 20) == ((172U << 4) | 1U) || (a >> 16) == ((192U << 8) | 168U) ||
         (a >> 16) == ((169U << 8) | 254U) || (a >> 24) == 127;
}

std::vector<std::string> private_addresses() {
  std::vector<std::string> out;
  ifaddrs* list = nullptr;
  if (::getifaddrs(&list) != 0) return out;
  for (const ifaddrs* i = list; i != nullptr; i = i->ifa_next) {
    if (i->ifa_addr == nullptr || i->ifa_addr->sa_family != AF_INET) continue;
    const auto* in = reinterpret_cast<const sockaddr_in*>(i->ifa_addr);
    const std::uint32_t a = ntohl(in->sin_addr.s_addr);
    if (!lan_peer(a) || (a >> 24) == 127) continue;  // loopback is not reachable from a phone
    // Bridges for containers and virtual machines are not where a phone is.
    const std::string_view name(i->ifa_name != nullptr ? i->ifa_name : "");
    if (name.starts_with("docker") || name.starts_with("br-") || name.starts_with("virbr") ||
        name.starts_with("veth") || name.starts_with("vmnet") || name.starts_with("vboxnet") ||
        name.starts_with("lxc") || name.starts_with("podman") || name.starts_with("cni"))
      continue;
    char buf[INET_ADDRSTRLEN] = {};
    if (::inet_ntop(AF_INET, &in->sin_addr, buf, sizeof(buf)) != nullptr) out.emplace_back(buf);
  }
  ::freeifaddrs(list);
  return out;
}

HttpTransport::HttpTransport(HttpConfig config) : config_(std::move(config)) {
  if (config_.token.empty()) config_.token = random_token();
  if (config_.static_dir.empty()) config_.static_dir = HUYSYNC_WEBUI_DIR;
}

HttpTransport::~HttpTransport() { stop(); }

bool HttpTransport::serves_web_ui() const {
  std::error_code ec;
  return std::filesystem::exists(config_.static_dir / "index.html", ec) &&
         std::filesystem::exists(config_.static_dir / "app.js", ec);
}

Status HttpTransport::start(api::TransportSink& sink) {
  if (config_.bind != "127.0.0.1" && config_.bind != "localhost") {
    return Error{ErrorCode::kPermission, "the web UI only listens on 127.0.0.1"};
  }
  sink_ = &sink;
  listen_.reset(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  if (!listen_.valid()) return Error{ErrorCode::kIo, "socket failed"};
  const int one = 1;
  ::setsockopt(listen_.get(), SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(config_.port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(listen_.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0 ||
      ::listen(listen_.get(), 16) != 0) {
    return Error{ErrorCode::kIo, std::string("cannot listen: ") + std::strerror(errno)};
  }
  socklen_t len = sizeof(addr);
  ::getsockname(listen_.get(), reinterpret_cast<sockaddr*>(&addr), &len);
  port_ = ntohs(addr.sin_port);
  if (config_.remote_port) {
    if (!config_.pair || !config_.authorise_device)
      return Error{ErrorCode::kInvalidArgument, "the phone remote needs pairing"};
    auto fd = listen_on(config_.remote_bind, *config_.remote_port, remote_port_);
    if (!fd) return fd.error();
    remote_listen_ = std::move(*fd);
    // Listening on one address: that is the only one a phone can use. On all of them: this machine's
    // private addresses.
    if (config_.remote_bind != "0.0.0.0") {
      remote_hosts_.push_back(config_.remote_bind + ":" + std::to_string(remote_port_));
    } else {
      for (const auto& a : private_addresses())
        remote_hosts_.push_back(a + ":" + std::to_string(remote_port_));
    }
  }
  wake_.reset(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
  thread_ = std::jthread([this](const std::stop_token& st) { loop(st); });
  return ok_status();
}

void HttpTransport::stop() {
  if (thread_.joinable()) {
    thread_.request_stop();
    wake();
    thread_.join();
  }
  std::vector<api::ClientId> clients;
  {
    const std::lock_guard lock(mutex_);
    for (auto& [c, fd] : by_client_) clients.push_back(c);
    by_client_.clear();
    conns_.clear();
  }
  if (sink_ != nullptr) {
    for (auto c : clients) sink_->on_close(c);
  }
  listen_.reset();
  remote_listen_.reset();
}

void HttpTransport::wake() const noexcept {
  const std::uint64_t one = 1;
  if (wake_.valid()) [[maybe_unused]]
    const auto n = ::write(wake_.get(), &one, sizeof(one));
}

std::vector<std::string> HttpTransport::remote_hosts() const { return remote_hosts_; }

bool HttpTransport::restricted(api::ClientId client) const {
  const std::lock_guard lock(remote_mutex_);
  return remote_clients_.contains(client);
}

std::string HttpTransport::scope(api::ClientId client) const {
  const std::lock_guard lock(remote_mutex_);
  const auto it = remote_clients_.find(client);
  return it == remote_clients_.end() ? std::string() : it->second;
}

std::string HttpTransport::security_headers(const Conn& c) const {
  const std::string p = std::to_string(port_);
  const std::string connect = c.remote && c.request ? (c.tls ? "wss://" : "ws://") + c.request->header("host")
                                                    : "ws://127.0.0.1:" + p + " ws://localhost:" + p;
  const std::string media = config_.media_origin.empty() || c.remote ? "" : " " + config_.media_origin;
  return "Content-Security-Policy: default-src 'self'; connect-src 'self' " + connect + "; media-src 'self'" +
         media +
         "; font-src 'self' data:; frame-ancestors 'none'\r\n"
         "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\nCache-Control: no-store\r\n";
}

void HttpTransport::respond(Conn& c, int status, std::string_view type, std::string_view body, bool close) {
  c.out += "HTTP/1.1 " + std::to_string(status) + " " + reason(status) +
           "\r\nContent-Type: " + std::string(type) + "\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\n" + security_headers(c) + (close ? "Connection: close\r\n" : "") + "\r\n";
  c.out.append(body);
  if (close) c.state = State::kClosing;
}

bool HttpTransport::authorised(const HttpRequest& r) const {
  const std::string auth = r.header("authorization");
  if (auth.starts_with("Bearer ") && equal_ct(std::string_view(auth).substr(7), config_.token)) return true;
  const auto q = query_param(r.query, "token");
  return q && equal_ct(*q, config_.token);
}

void HttpTransport::recheck_devices() {
  if (!config_.device_revision) return;
  const std::uint64_t rev = config_.device_revision();
  if (rev == seen_revision_) return;
  seen_revision_ = rev;
  std::vector<std::pair<int, std::string>> held;
  {
    const std::lock_guard lock(mutex_);
    for (const auto& [fd, c] : conns_) {
      if (!c.device_token.empty() && (c.state == State::kWebSocket || c.state == State::kStream))
        held.emplace_back(fd, c.device_token);
    }
  }
  // Outside the lock: authorising takes the device list's own lock.
  std::vector<int> gone;
  for (const auto& [fd, token] : held) {
    if (!config_.authorise_device(token)) gone.push_back(fd);
  }
  const std::lock_guard lock(mutex_);
  for (const int fd : gone) {
    const auto it = conns_.find(fd);
    if (it == conns_.end()) continue;
    it->second.out += ws_frame(WsOpcode::kClose, {});
    it->second.state = State::kClosing;
  }
}

bool HttpTransport::accept_upgrade(Conn& c) {
  const HttpRequest& r = *c.request;
  const std::string key = r.header("sec-websocket-key");
  std::string upgrade = r.header("upgrade");
  for (auto& ch : upgrade) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  if (upgrade != "websocket" || key.empty() || r.header("sec-websocket-version") != "13") {
    respond(c, 400, "text/plain", "WebSocket upgrade expected\n");
    return false;
  }
  c.out +=
      "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: "
      "Upgrade\r\nSec-WebSocket-Accept: " +
      websocket_accept(key) + "\r\n\r\n";
  return true;
}

void HttpTransport::upgrade(Conn& c) {
  if (!accept_upgrade(c)) return;
  c.state = State::kWebSocket;
  c.client = next_client_++;
  by_client_[c.client] = c.fd.get();
  if (c.remote) {
    const std::lock_guard lock(remote_mutex_);
    remote_clients_[c.client] = c.grant.scope;
  }
}

void HttpTransport::pair(Conn& c) {
  if (c.request->method != "POST") {
    respond(c, 405, "text/plain", "POST only\n");
    return;
  }
  const auto j = api::Json::parse(c.in.substr(0, c.body_needed), nullptr, false);
  if (!j.is_object() || !j.contains("code") || !j["code"].is_string() ||
      j["code"].get_ref<const std::string&>().size() > 32) {
    respond(c, 400, "application/json", R"({"error":"a code is needed"})");
    return;
  }
  const std::string name =
      j.contains("name") && j["name"].is_string() ? j["name"].get<std::string>() : "phone";
  auto token = config_.pair(j["code"].get<std::string>(), name.substr(0, 64));
  if (!token) {
    respond(c, 403, "application/json", api::dump(api::Json{{"error", token.error().message}}));
    return;
  }
  respond(c, 200, "application/json", api::dump(api::Json{{"token", *token}}));
}

// The phone remote's requests: the same paths, but a Host and an Origin of this machine's network
// address, and device tokens instead of the session token.
// What a phone needs before it can trust HTTPS here: the authority's certificate (Android), the same as an
// iOS profile, and its fingerprint to compare with the one the computer shows. `host` was checked against
// this machine's addresses before this is called, so it is safe to write into the page.
void HttpTransport::serve_setup(Conn& c, const std::string& host) {
  const std::string& path = c.request->path;
  if (path == "/authority.crt") {
    respond(c, 200, "application/x-x509-ca-cert", config_.authority_pem);
    return;
  }
  if (path == "/huysync.mobileconfig") {
    respond(c, 200, "application/x-apple-aspen-config", config_.authority_profile);
    return;
  }
  const std::string page =
      "<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" "
      "content=\"width=device-width,initial-scale=1\"><title>HuygenSync: set up this phone</title>"
      "<style>body{font:16px/1.5 system-ui,sans-serif;max-width:34rem;margin:2rem auto;padding:0 1rem}"
      "code{word-break:break-all}a.b{display:inline-block;margin:.25rem 0;padding:.6rem "
      "1rem;border-radius:.6rem;"
      "background:#86652E;color:#fff;text-decoration:none}</style></head><body>"
      "<h1>Set up this phone</h1><p>HuygenSync talks to phones over HTTPS. This phone needs to trust this "
      "computer once.</p><h2>1. Get the certificate</h2>"
      "<p><a class=\"b\" href=\"/huysync.mobileconfig\">iPhone or iPad: download the profile</a><br>"
      "Then Settings, Profile Downloaded, Install; then General, About, Certificate Trust Settings, and "
      "turn on HuygenSync.</p><p><a class=\"b\" href=\"/authority.crt\">Android: download the "
      "certificate</a><br>Then Settings, Security, Encryption and credentials, Install a certificate, CA "
      "certificate.</p><h2>2. Check it is this computer's</h2><p>The fingerprint the phone shows must be:"
      "</p><p><code>" +
      config_.authority_sha256 +
      "</code></p><p>The computer shows the same one in "
      "Settings, Phone remote. If they differ, do not install it.</p><h2>3. Open HuygenSync</h2>"
      "<p><a class=\"b\" href=\"https://" +
      host + "/\">Open https://" + host + "/</a></p></body></html>";
  respond(c, 200, "text/html; charset=utf-8", page);
}

void HttpTransport::handle_remote(Conn& c) {
  const HttpRequest& r = *c.request;
  const std::string host = r.header("host");
  if (std::find(remote_hosts_.begin(), remote_hosts_.end(), host) == remote_hosts_.end()) {
    respond(c, 403, "text/plain", "unexpected Host\n");
    return;
  }
  // Plain HTTP on the HTTPS listener: the setup page and the authority, nothing else (no token, no API).
  if (config_.remote_tls && !c.tls) {
    serve_setup(c, host);
    return;
  }
  if (r.path == "/api/pair") {
    pair(c);
    return;
  }
  if (r.path == "/api/ws" || r.path == "/api/rpc" || r.path == "/api/stream" || r.path == "/api/mic") {
    const std::string origin = r.header("origin");
    const std::string scheme = c.tls ? "https://" : "http://";
    if ((r.path != "/api/rpc" || !origin.empty()) && origin != scheme + host) {
      respond(c, 403, "text/plain", "cross-origin requests are not allowed\n");
      return;
    }
    const std::string auth = r.header("authorization");
    const auto q = query_param(r.query, "token");
    const std::string token = auth.starts_with("Bearer ") ? auth.substr(7)
                              : q                         ? std::string(*q)
                                                          : std::string();
    const auto grant = token.empty() ? std::nullopt : config_.authorise_device(token);
    if (!grant) {
      respond(c, 401, "text/plain", "this device is not paired\n");
      return;
    }
    c.grant = *grant;
    c.device_token = token;
    if (r.path == "/api/stream" || r.path == "/api/mic") {
      // A guest speaker's audio (P21), or a paired phone's microphone (P22, never a guest's): their own
      // WebSockets, never API clients.
      const bool mic = r.path == "/api/mic";
      if (mic ? (!c.grant.scope.empty() || !config_.mic_attach)
              : (c.grant.scope != "speaker" || !config_.stream_attach)) {
        respond(c, 403, "text/plain",
                mic ? "only a paired phone may measure\n" : "only a guest speaker plays the group's sound\n");
        return;
      }
      auto endpoint = mic ? config_.mic_attach(c.grant) : config_.stream_attach(c.grant);
      if (!endpoint) {
        respond(c, 503, "text/plain", "too many guest speakers\n");
        return;
      }
      if (!accept_upgrade(c)) return;
      c.state = State::kStream;
      c.stream = std::move(endpoint);
      if (mic) c.ws.accept_binary();
      return;
    }
    if (r.path == "/api/ws") {
      if (r.method != "GET") {
        respond(c, 405, "text/plain", "GET only\n");
        return;
      }
      upgrade(c);
      return;
    }
    if (r.method != "POST") {
      respond(c, 405, "text/plain", "POST only\n");
      return;
    }
    c.state = State::kRpc;
    c.client = next_client_++;
    by_client_[c.client] = c.fd.get();
    {
      const std::lock_guard lock(remote_mutex_);
      remote_clients_[c.client] = c.grant.scope;
    }
    return;
  }
  serve_static(c);
}

void HttpTransport::serve_static(Conn& c) {
  const HttpRequest& r = *c.request;
  if (r.method != "GET") {
    respond(c, 405, "text/plain", "GET only\n");
    return;
  }
  const auto it = static_files().find(r.path);
  if (it == static_files().end()) {
    respond(c, 404, "text/plain", "not found\n");
    return;
  }
  // A folder without the built bundle (the sources, say) would give a blank page: say what is wrong.
  if (!serves_web_ui()) {
    respond(
        c, 503, "text/plain",
        "HuygenSync: the web UI is not built in " + config_.static_dir.string() +
            ".\nRun 'npm ci && npm run build' in apps/webui, or start huysyncd with --webui-dir pointing at "
            "a folder with index.html and app.js.\n");
    return;
  }
  std::ifstream f(config_.static_dir / it->second.file, std::ios::binary);
  if (!f) {
    respond(c, 404, "text/plain", "web UI files are not installed\n");
    return;
  }
  std::string body((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  respond(c, 200, it->second.type, body);
}

void HttpTransport::handle_request(Conn& c) {
  if (c.remote) {
    handle_remote(c);
    return;
  }
  const HttpRequest& r = *c.request;
  // The Host header must name this server: a page on another site resolving its name to 127.0.0.1
  // (DNS rebinding) cannot reach the API.
  const std::string host = r.header("host");
  const std::string p = std::to_string(port_);
  if (host != "127.0.0.1:" + p && host != "localhost:" + p) {
    respond(c, 403, "text/plain", "unexpected Host\n");
    return;
  }
  if (r.path == "/api/ws" || r.path == "/api/rpc") {
    const std::string origin = r.header("origin");
    if (!origin.empty() && !origin_allowed(origin, port_)) {
      respond(c, 403, "text/plain", "cross-origin requests are not allowed\n");
      return;
    }
    if (!authorised(r)) {
      respond(c, 401, "text/plain", "token required\n");
      return;
    }
    if (r.path == "/api/ws") {
      if (origin.empty()) {  // browsers always send it for WebSockets; require it
        respond(c, 403, "text/plain", "Origin required\n");
        return;
      }
      if (r.method != "GET") {
        respond(c, 405, "text/plain", "GET only\n");
        return;
      }
      upgrade(c);
      return;
    }
    if (r.method != "POST") {
      respond(c, 405, "text/plain", "POST only\n");
      return;
    }
    // Body was collected by on_readable; hand it to the API as a one-shot client.
    c.state = State::kRpc;
    c.client = next_client_++;
    by_client_[c.client] = c.fd.get();
    return;
  }
  serve_static(c);
}

bool HttpTransport::on_readable(Conn& c) {
  char buf[8192];
  if (c.remote && config_.remote_tls && !c.sniffed) {
    // A TLS connection opens with a handshake record (0x16); anything else is plain HTTP.
    unsigned char first = 0;
    const ssize_t n = ::recv(c.fd.get(), &first, 1, MSG_PEEK);
    if (n == 0) return false;
    if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
    c.sniffed = true;
    if (first == 0x16) {
      auto s = config_.remote_tls->accept(c.fd.get());
      if (!s) return false;
      c.tls = std::move(*s);
    }
  }
  for (;;) {
    if (c.tls) {
      const long n = c.tls->read(buf, sizeof(buf));
      if (n == 0 || n == backends::tls::TlsSession::kFail) return false;
      if (n == backends::tls::TlsSession::kWant) break;
      c.in.append(buf, static_cast<std::size_t>(n));
      if (c.in.size() > kMaxHeadBytes + kMaxBodyBytes) return false;
      continue;
    }
    const ssize_t n = ::recv(c.fd.get(), buf, sizeof(buf), 0);
    if (n == 0) return false;
    if (n < 0) {
      if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) break;
      return false;
    }
    c.in.append(buf, static_cast<std::size_t>(n));
    if (c.in.size() > kMaxHeadBytes + kMaxBodyBytes) return false;
  }
  if (c.state == State::kHead) {
    auto head = parse_request_head(c.in);
    if (!head) {
      respond(c, 400, "text/plain", "bad request\n");
      return true;
    }
    if (!*head) return true;  // need more
    c.request = std::move(**head);
    c.in.erase(0, c.request->head_bytes);
    const std::string cl = c.request->header("content-length");
    std::size_t len = 0;
    for (char ch : cl) {
      if (ch < '0' || ch > '9' || len > kMaxBodyBytes) {
        respond(c, 413, "text/plain", "bad or excessive length\n");
        return true;
      }
      len = len * 10 + static_cast<std::size_t>(ch - '0');
    }
    if (len > kMaxBodyBytes) {
      respond(c, 413, "text/plain", "too large\n");
      return true;
    }
    c.body_needed = len;
    c.state = State::kBody;
  }
  if (c.state == State::kBody) {
    if (c.in.size() < c.body_needed) return true;
    handle_request(c);
    if (c.state == State::kRpc) {
      std::string body = c.in.substr(0, c.body_needed);
      c.in.clear();
      sink_->on_open(c.client);
      sink_->on_message(c.client, std::move(body));
    }
    return true;
  }
  if (c.state == State::kWebSocket || c.state == State::kStream) {
    auto msgs = c.ws.feed(c.in);
    if (!msgs) return false;
    for (auto& m : *msgs) {
      if (m.opcode == WsOpcode::kBinary && c.stream) {
        c.stream->on_binary(m.payload);
      } else if (m.opcode == WsOpcode::kText && c.stream) {
        std::string reply;
        c.stream->on_text(m.payload, reply);
        if (!reply.empty()) c.out += ws_frame(WsOpcode::kText, reply);
      } else if (m.opcode == WsOpcode::kText) {
        sink_->on_message(c.client, std::move(m.payload));
      } else if (m.opcode == WsOpcode::kPing) {
        c.out += ws_frame(WsOpcode::kPong, m.payload);
      } else if (m.opcode == WsOpcode::kClose) {
        c.out += ws_frame(WsOpcode::kClose, {});
        c.state = State::kClosing;
      }
    }
  }
  return true;
}

void HttpTransport::accept_all(int listen_fd, bool remote) {
  for (;;) {
    sockaddr_in peer{};
    socklen_t len = sizeof(peer);
    backends::posix::UniqueFd fd(
        ::accept4(listen_fd, reinterpret_cast<sockaddr*>(&peer), &len, SOCK_CLOEXEC | SOCK_NONBLOCK));
    if (!fd.valid()) return;
    if (conns_.size() >= 64) continue;  // a hard cap on connections
    // The phone remote serves this network only: a peer from anywhere else is closed at once.
    if (remote && (peer.sin_family != AF_INET || !lan_peer(ntohl(peer.sin_addr.s_addr)))) continue;
    const int key = fd.get();
    conns_[key].fd = std::move(fd);
    conns_[key].remote = remote;
  }
}

bool HttpTransport::send(api::ClientId client, std::string message) {
  {
    const std::lock_guard lock(mutex_);
    const auto it = by_client_.find(client);
    if (it == by_client_.end()) return false;
    Conn& c = conns_.at(it->second);
    if (c.state == State::kWebSocket) {
      if (c.out.size() > (8U << 20)) {  // a browser tab that stopped reading is dropped
        c.state = State::kClosing;
      } else {
        c.out += ws_frame(WsOpcode::kText, message);
      }
    } else if (c.state == State::kRpc) {
      // A one-shot client only wants its response, not broadcast events or telemetry.
      const auto j = api::Json::parse(message, nullptr, false);
      if (j.is_discarded() || !j.contains("id")) return true;
      respond(c, 200, "application/json", message);
    }
  }
  wake();
  return true;
}

void HttpTransport::close(api::ClientId client) {
  {
    const std::lock_guard lock(mutex_);
    const auto it = by_client_.find(client);
    if (it == by_client_.end()) return;
    conns_.at(it->second).state = State::kClosing;
  }
  wake();
}

void HttpTransport::loop(const std::stop_token& st) {
  std::vector<pollfd> fds;
  int drain_rounds = 0;
  for (;;) {
    if (st.stop_requested()) {
      // Flush queued responses before closing; bounded.
      bool pending = false;
      {
        const std::lock_guard lock(mutex_);
        for (const auto& [fd, c] : conns_) pending = pending || !c.out.empty();
      }
      if (!pending || ++drain_rounds > 20) break;
    }
    recheck_devices();
    fds.clear();
    fds.push_back({listen_.get(), POLLIN, 0});
    fds.push_back({wake_.get(), POLLIN, 0});
    fds.push_back({remote_listen_.valid() ? remote_listen_.get() : -1, POLLIN, 0});  // -1: ignored by poll
    bool streaming = false;
    {
      const std::lock_guard lock(mutex_);
      for (auto& [fd, c] : conns_) {
        // A guest speaker's audio: as much as is ready, without letting one slow phone hoard memory.
        if (c.state == State::kStream && c.stream) {
          streaming = true;
          std::string block;
          while (c.out.size() < kMaxStreamBacklog && c.stream->next_block(block))
            c.out += ws_frame(WsOpcode::kBinary, block);
        }
        short ev = POLLIN;
        if (!c.out.empty() || (c.tls && c.tls->wants_write())) ev = static_cast<short>(ev | POLLOUT);
        fds.push_back({fd, ev, 0});
      }
    }
    // Audio for guest speakers arrives from the output threads without a wake-up (they may not make system
    // calls): it is collected every 10 ms while any guest speaker is connected.
    const int timeout_ms = st.stop_requested() ? 50 : streaming ? 10 : -1;
    if (::poll(fds.data(), fds.size(), timeout_ms) < 0 && errno != EINTR) break;
    if ((fds[1].revents & POLLIN) != 0) {
      std::uint64_t v = 0;
      [[maybe_unused]] const auto n = ::read(wake_.get(), &v, sizeof(v));
    }
    std::vector<api::ClientId> opened;
    std::vector<api::ClientId> closed;
    {
      const std::lock_guard lock(mutex_);
      if ((fds[0].revents & POLLIN) != 0 && !st.stop_requested()) accept_all(listen_.get(), false);
      if ((fds[2].revents & POLLIN) != 0 && !st.stop_requested()) accept_all(remote_listen_.get(), true);
      for (std::size_t i = 3; i < fds.size(); ++i) {
        auto it = conns_.find(fds[i].fd);
        if (it == conns_.end()) continue;
        Conn& c = it->second;
        bool alive = true;
        const bool was_ws = c.state == State::kWebSocket;
        if ((fds[i].revents & POLLIN) != 0) alive = on_readable(c);
        if (!was_ws && c.state == State::kWebSocket) opened.push_back(c.client);
        if (alive && c.tls && c.out.empty() && c.tls->wants_write() && (fds[i].revents & POLLOUT) != 0)
          alive = on_readable(c);  // the handshake waits to write: driving it reads whatever comes too
        if (alive && !c.out.empty() && (fds[i].revents & POLLOUT) != 0) {
          if (c.tls) {
            const long n = c.tls->write(c.out.data(), c.out.size());
            if (n > 0) c.out.erase(0, static_cast<std::size_t>(n));
            if (n == backends::tls::TlsSession::kFail) alive = false;
          } else {
            const ssize_t n = ::send(c.fd.get(), c.out.data(), c.out.size(), MSG_NOSIGNAL);
            if (n > 0) c.out.erase(0, static_cast<std::size_t>(n));
            if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) alive = false;
          }
        }
        if ((fds[i].revents & (POLLERR | POLLHUP)) != 0 && (fds[i].revents & POLLIN) == 0) alive = false;
        if (c.state == State::kClosing && c.out.empty()) alive = false;
        if (!alive) {
          if (c.client != 0) {
            by_client_.erase(c.client);
            closed.push_back(c.client);
            const std::lock_guard remote_lock(remote_mutex_);
            remote_clients_.erase(c.client);
          }
          if (c.stream) c.stream->closed();
          conns_.erase(it);
        }
      }
    }
    // Sink callbacks run without our lock held: the sink may call send() synchronously.
    for (auto c : opened) sink_->on_open(c);
    for (auto c : closed) sink_->on_close(c);
  }
}

}  // namespace huysync::webui
