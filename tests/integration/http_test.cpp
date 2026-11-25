#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "huysync/util/system_clock.hpp"

#include "http/http_transport.hpp"
#include "posix/unique_fd.hpp"
#include "support/api_harness.hpp"
#include "webaudio/phone_mic.hpp"
#include "webaudio/webaudio.hpp"

using namespace huysync;
using namespace std::chrono_literals;
using api::Json;

namespace {

// A tiny blocking HTTP/WebSocket client for tests.
class Client {
 public:
  explicit Client(std::uint16_t port) : fd_(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::connect(fd_.get(), reinterpret_cast<const sockaddr*>(&a), sizeof(a)) == 0);
  }
  void send(std::string_view s) {
    REQUIRE(::send(fd_.get(), s.data(), s.size(), MSG_NOSIGNAL) == static_cast<ssize_t>(s.size()));
  }
  // Reads until `until` is in the buffer or the peer closes (bounded by a timeout).
  std::string read_until(std::string_view until, std::chrono::milliseconds timeout = 5s) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (buf_.find(until) == std::string::npos && std::chrono::steady_clock::now() < deadline) {
      pollfd p{fd_.get(), POLLIN, 0};
      if (::poll(&p, 1, 100) <= 0) continue;
      char tmp[8192];
      const ssize_t n = ::recv(fd_.get(), tmp, sizeof(tmp), 0);
      if (n <= 0) break;
      buf_.append(tmp, static_cast<std::size_t>(n));
    }
    return buf_;
  }
  std::string& buffer() { return buf_; }
  void ws_send(std::string_view text) {
    std::string f;
    f.push_back(static_cast<char>(0x81));
    const unsigned char mask[4] = {1, 2, 3, 4};
    if (text.size() < 126) {
      f.push_back(static_cast<char>(0x80 | text.size()));
    } else {
      f.push_back(static_cast<char>(0x80 | 126));
      f.push_back(static_cast<char>(text.size() >> 8));
      f.push_back(static_cast<char>(text.size() & 0xFF));
    }
    f.append(reinterpret_cast<const char*>(mask), 4);
    for (std::size_t i = 0; i < text.size(); ++i) f.push_back(static_cast<char>(text[i] ^ mask[i % 4]));
    send(f);
  }
  // Pops one server text frame from the buffer if complete.
  std::optional<std::string> ws_pop() {
    if (buf_.size() < 2) return std::nullopt;
    std::size_t len = static_cast<unsigned char>(buf_[1]) & 0x7F;
    std::size_t at = 2;
    if (len == 126) {
      if (buf_.size() < 4) return std::nullopt;
      len = (static_cast<std::size_t>(static_cast<unsigned char>(buf_[2])) << 8) |
            static_cast<unsigned char>(buf_[3]);
      at = 4;
    } else if (len == 127) {
      if (buf_.size() < 10) return std::nullopt;
      len = 0;
      for (int i = 0; i < 8; ++i)
        len = (len << 8) | static_cast<unsigned char>(buf_[static_cast<std::size_t>(2 + i)]);
      at = 10;
    }
    if (buf_.size() < at + len) return std::nullopt;
    std::string s = buf_.substr(at, len);
    buf_.erase(0, at + len);
    return s;
  }
  void pump(std::chrono::milliseconds t = 100ms) {
    pollfd p{fd_.get(), POLLIN, 0};
    if (::poll(&p, 1, static_cast<int>(t.count())) <= 0) return;
    char tmp[65536];
    const ssize_t n = ::recv(fd_.get(), tmp, sizeof(tmp), 0);
    if (n > 0) buf_.append(tmp, static_cast<std::size_t>(n));
  }

 private:
  backends::posix::UniqueFd fd_;
  std::string buf_;
};

std::string get(std::uint16_t port, const std::string& path, const std::string& extra = {}) {
  Client c(port);
  c.send("GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) + "\r\n" + extra + "\r\n");
  return c.read_until("\r\n\r\n</never>", 2s);
}

webui::HttpConfig local_config() {
  webui::HttpConfig c;
  c.static_dir = std::string(HUYSYNC_TEST_WEBUI_DIR);
  c.token = std::string(64, 'f');
  return c;
}

int status_of(const std::string& response) {
  return response.size() > 12 ? std::stoi(response.substr(9, 3)) : 0;
}

std::string ws_upgrade(std::uint16_t port, const std::string& query, const std::string& origin) {
  return "GET /api/ws" + query + " HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
         "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
         "Sec-WebSocket-Version: 13\r\n" +
         (origin.empty() ? "" : "Origin: " + origin + "\r\n") + "\r\n";
}

}  // namespace

TEST_CASE("the web UI server refuses anything but localhost", "[webui][integration]") {
  webui::HttpConfig any;
  any.bind = "0.0.0.0";
  webui::HttpTransport t(any);
  api::InProcessTransport dummy;
  struct NullSink : api::TransportSink {
    void on_open(api::ClientId) override {}
    void on_message(api::ClientId, std::string) override {}
    void on_close(api::ClientId) override {}
  } sink;
  REQUIRE(t.start(sink).error().code == ErrorCode::kPermission);
  webui::HttpTransport generated(webui::HttpConfig{});
  REQUIRE(generated.token().size() == 64);
}

TEST_CASE("web UI: static files, tokens, origins and telemetry", "[webui][integration]") {
  // A deterministic API server over a simulated engine, served over real HTTP on loopback.
  test::SimRig rig;
  backends::fake::FakeProvider provider(rig.clock());
  for (int i = 0; i < 2; ++i)
    provider.add(test::fake_config("spk" + std::to_string(i), 48000, 0, std::chrono::milliseconds(80)));
  api::Services s;
  s.providers.push_back(&provider);
  api::ApiServerConfig cfg;
  cfg.threaded = false;
  // The transport is declared first so it outlives the server.
  webui::HttpTransport http(local_config());
  api::ApiServer server(rig.engine(), rig.clock(), s, cfg);
  server.add_transport(http);
  REQUIRE(server.start().ok());
  rig.start();
  const auto port = http.port();
  const std::string token(64, 'f');

  // Static files: served, typed, and referencing only local assets.
  for (const char* path : {"/", "/app.js", "/style.css", "/favicon.svg", "/favicon-ok.svg",
                           "/favicon-drift.svg", "/favicon-out.svg"}) {
    const auto r = get(port, path);
    INFO(path);
    REQUIRE(status_of(r) == 200);
    REQUIRE(r.find("Content-Security-Policy: default-src 'self'") != std::string::npos);
    REQUIRE(r.find("X-Content-Type-Options: nosniff") != std::string::npos);
    // Fonts are inlined into style.css; nothing else may come from a data: URI.
    REQUIRE(r.find("font-src 'self' data:;") != std::string::npos);
    REQUIRE(r.find("script-src") == std::string::npos);
  }
  // The manual is the same page at its own address, readable without a session token.
  {
    const auto manual = get(port, "/manual");
    REQUIRE(status_of(manual) == 200);
    REQUIRE(manual.substr(manual.find("\r\n\r\n")) == get(port, "/").substr(get(port, "/").find("\r\n\r\n")));
  }
  const auto index = get(port, "/");
  REQUIRE(index.find("text/html") != std::string::npos);
  for (const char* external : {"src=\"http", "href=\"http", "src=\"//", "href=\"//", "@import"}) {
    INFO(external);
    REQUIRE(index.find(external) == std::string::npos);
  }
  // The page is the built bundle: one script, one stylesheet, nothing fetched from anywhere else. (That
  // untrusted names never become HTML is checked on the web UI's own source: src/safety.test.ts. The
  // bundle holds React, whose runtime names innerHTML itself.)
  REQUIRE(index.find("src=\"./app.js\"") != std::string::npos);
  REQUIRE(index.find("href=\"./style.css\"") != std::string::npos);
  const auto script = get(port, "/app.js");
  for (const char* fetch : {"fetch(\"http", "fetch('http", "new WebSocket(\"ws", "importScripts"}) {
    INFO(fetch);
    REQUIRE(script.find(fetch) == std::string::npos);
  }
  REQUIRE(status_of(get(port, "/../../etc/passwd")) == 404);
  REQUIRE(status_of(get(port, "/secret.txt")) == 404);

  // DNS rebinding: a foreign Host header is refused even for static files.
  {
    Client c(port);
    c.send("GET / HTTP/1.1\r\nHost: evil.example\r\n\r\n");
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 403);
  }
  // The API needs the token, and a WebSocket needs this server's Origin.
  const std::string origin = "http://127.0.0.1:" + std::to_string(port);
  {
    Client c(port);
    c.send(ws_upgrade(port, "", origin));
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 401);
  }
  {
    Client c(port);
    c.send(ws_upgrade(port, "?token=" + std::string(64, 'e'), origin));
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 401);
  }
  {
    Client c(port);
    c.send(ws_upgrade(port, "?token=" + token, "https://evil.example"));
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 403);
  }
  {
    Client c(port);
    c.send(ws_upgrade(port, "?token=" + token, ""));
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 403);
  }
  // One-shot RPC with a bearer token.
  {
    const std::string body = R"({"jsonrpc":"2.0","id":7,"method":"engine.status"})";
    Client c(port);
    c.send("POST /api/rpc HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
           "\r\nAuthorization: Bearer " + token + "\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\n\r\n" + body);
    for (int i = 0; i < 50 && c.buffer().find("\"id\":7") == std::string::npos; ++i) {
      server.run_pending();
      c.pump();
    }
    REQUIRE(status_of(c.buffer()) == 200);
    REQUIRE(c.buffer().find("\"running\":true") != std::string::npos);
  }
  {
    Client c(port);
    c.send("POST /api/rpc HTTP/1.1\r\nHost: 127.0.0.1:" + std::to_string(port) +
           "\r\nContent-Length: 2\r\n\r\n{}");
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 401);
  }

  // A real WebSocket session: commands, then telemetry that matches the engine.
  Client ws(port);
  ws.send(ws_upgrade(port, "?token=" + token, origin));
  const auto hs = ws.read_until("\r\n\r\n");
  REQUIRE(status_of(hs) == 101);
  REQUIRE(hs.find("Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != std::string::npos);
  ws.buffer().erase(0, ws.buffer().find("\r\n\r\n") + 4);
  auto rpc = [&](int id, const std::string& method, const Json& params) {
    ws.ws_send(api::dump(Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}}));
    for (int i = 0; i < 100; ++i) {
      server.run_pending();
      ws.pump(20ms);
      while (auto m = ws.ws_pop()) {
        auto j = Json::parse(*m);
        if (j.contains("id") && j["id"] == id) return j;
      }
    }
    return Json();
  };
  REQUIRE(rpc(1, "group.add", {{"id", "spk0"}}).contains("result"));
  REQUIRE(rpc(2, "telemetry.subscribe", {{"rate_hz", 10}}).contains("result"));
  std::vector<Json> frames;
  for (int ms = 0; ms < 3000; ++ms) {
    rig.clock().advance(1ms);
    rig.engine().step();
    server.run_pending();
    if (ms % 50 == 0) ws.pump(5ms);
    while (auto m = ws.ws_pop()) {
      auto j = Json::parse(*m);
      if (j.value("method", "") == "telemetry") frames.push_back(j["params"]);
    }
  }
  for (int i = 0; i < 20; ++i) {
    ws.pump(20ms);
    while (auto m = ws.ws_pop()) {
      auto j = Json::parse(*m);
      if (j.value("method", "") == "telemetry") frames.push_back(j["params"]);
    }
  }
  REQUIRE(frames.size() >= 25);
  const auto o = rig.engine().output(DeviceId{"spk0"});
  REQUIRE(frames.back()["devices"][0]["id"] == "spk0");
  REQUIRE(frames.back()["devices"][0]["state"] == std::string(engine::to_string(o->state)));
  server.stop();
}

TEST_CASE("remote_04_the_phone_listener_pairs_and_restricts", "[webui][integration][remote]") {
  REQUIRE(webui::lan_peer((192U << 24) | (168U << 16) | 1U));
  REQUIRE(webui::lan_peer((10U << 24) | 5U));
  REQUIRE(webui::lan_peer((172U << 24) | (20U << 16)));
  REQUIRE_FALSE(webui::lan_peer((172U << 24) | (32U << 16)));
  REQUIRE_FALSE(webui::lan_peer((8U << 24) | 8U));
  REQUIRE(webui::lan_peer((127U << 24) | 1U));

  test::SimRig rig;
  backends::fake::FakeProvider provider(rig.clock());
  provider.add(test::fake_config("spk0", 48000, 0, std::chrono::milliseconds(80)));
  api::Services s;
  s.providers.push_back(&provider);
  util::FakeWallClock wall{1'800'000'000};
  std::uint32_t n = 0;
  api::RemoteAccess remote(rig.clock(), wall, nullptr, [&n](std::size_t bytes) {
    std::string out;
    for (std::size_t i = 0; i < bytes; ++i) out += static_cast<char>(++n * 53U);
    return out;
  });
  webui::HttpConfig hc = local_config();
  hc.remote_port = 0;
  hc.remote_bind = "127.0.0.1";
  hc.pair = [&remote](std::string_view code, std::string_view name) { return remote.pair(code, name); };
  hc.authorise_device = [&remote](std::string_view t) -> std::optional<webui::DeviceGrant> {
    const auto d = remote.authorise(t);
    if (!d) return std::nullopt;
    return webui::DeviceGrant{d->id, d->name, d->scope};
  };
  webui::HttpTransport http(hc);
  api::ApiServerConfig cfg;
  cfg.threaded = false;
  cfg.remote = &remote;
  cfg.remote_endpoint = [&http] { return Json{{"enabled", true}, {"port", http.remote_port()}}; };
  api::ApiServer server(rig.engine(), rig.clock(), s, cfg);
  server.add_transport(http);
  REQUIRE(server.start().ok());
  rig.start();
  const auto rp = http.remote_port();
  REQUIRE(rp != 0);
  REQUIRE(rp != http.port());
  const std::string host = "127.0.0.1:" + std::to_string(rp);
  auto request = [&](const std::string& head, const std::string& body = {}) {
    Client c(rp);
    c.send(head + (body.empty() ? "" : "Content-Length: " + std::to_string(body.size()) + "\r\n") + "\r\n" +
           body);
    for (int i = 0; i < 50 && c.buffer().find("\r\n\r\n") == std::string::npos; ++i) {
      server.run_pending();
      c.pump();
    }
    for (int i = 0; i < 10; ++i) {
      server.run_pending();
      c.pump(20ms);
    }
    return c.buffer();
  };
  // The page itself is served; the API is not, without a paired token.
  REQUIRE(status_of(request("GET / HTTP/1.1\r\nHost: " + host + "\r\n")) == 200);
  REQUIRE(request("GET / HTTP/1.1\r\nHost: " + host + "\r\n").find("connect-src 'self' ws://" + host) !=
          std::string::npos);
  REQUIRE(status_of(request("GET / HTTP/1.1\r\nHost: evil.example:" + std::to_string(rp) + "\r\n")) == 403);
  const std::string rpc_head = "POST /api/rpc HTTP/1.1\r\nHost: " + host + "\r\n";
  const std::string status = R"({"jsonrpc":"2.0","huysync":1,"id":1,"method":"engine.status"})";
  REQUIRE(status_of(request(rpc_head, status)) == 401);
  // The computer's session token does not open the phone listener.
  REQUIRE(status_of(request(rpc_head + "Authorization: Bearer " + std::string(64, 'f') + "\r\n", status)) ==
          401);

  // Pairing: a wrong code is refused; the shown one gives a token, once.
  const std::string pair_head = "POST /api/pair HTTP/1.1\r\nHost: " + host + "\r\n";
  REQUIRE(status_of(request(pair_head, R"({"code":"ZZZZZZZZ","name":"phone"})")) == 403);
  const auto code = remote.begin_pairing().code;
  const auto paired = request(pair_head, R"({"code":")" + code + R"(","name":"Pixel"})");
  REQUIRE(status_of(paired) == 200);
  const auto token = Json::parse(paired.substr(paired.find("\r\n\r\n") + 4))["token"].get<std::string>();
  REQUIRE(token.size() == 64);
  REQUIRE(status_of(request(pair_head, R"({"code":")" + code + R"(","name":"Pixel"})")) == 403);

  // With it: the API answers, but not what only this computer may do.
  const std::string auth = rpc_head + "Authorization: Bearer " + token + "\r\n";
  const auto ok = request(auth, status);
  REQUIRE(status_of(ok) == 200);
  REQUIRE(ok.find("\"running\":true") != std::string::npos);
  const auto refused = request(auth, R"({"jsonrpc":"2.0","huysync":1,"id":2,"method":"engine.shutdown"})");
  REQUIRE(refused.find("only from the computer itself") != std::string::npos);
  const auto pair_again = request(auth, R"({"jsonrpc":"2.0","huysync":1,"id":3,"method":"remote.pair"})");
  REQUIRE(pair_again.find("only from the computer itself") != std::string::npos);
  // A WebSocket from a page on another origin is refused even with the token.
  {
    Client c(rp);
    c.send("GET /api/ws?token=" + token + " HTTP/1.1\r\nHost: " + host +
           "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
           "Sec-WebSocket-Version: 13\r\nOrigin: http://evil.example\r\n\r\n");
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 403);
  }
  {
    Client c(rp);
    c.send("GET /api/ws?token=" + token + " HTTP/1.1\r\nHost: " + host +
           "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
           "Sec-WebSocket-Version: 13\r\nOrigin: http://" +
           host + "\r\n\r\n");
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 101);
  }
  // A guest listener (P20): their own output only, nothing else, and the page is told who it is.
  {
    const auto invited = remote.invite("listener:spk0", "Anna", std::chrono::hours(1));
    REQUIRE(invited.ok());
    const std::string guest = rpc_head + "Authorization: Bearer " + invited->first + "\r\n";
    const auto own = request(
        guest,
        R"({"jsonrpc":"2.0","huysync":1,"id":4,"method":"output.set_gain","params":{"id":"spk0","gain":0.5}})");
    REQUIRE(own.find("only change their own") == std::string::npos);
    const auto group = request(
        guest, R"({"jsonrpc":"2.0","huysync":1,"id":5,"method":"group.set_volume","params":{"gain":0.5}})");
    REQUIRE(group.find("a listener may only change their own headphones") != std::string::npos);
    const auto other = request(
        guest,
        R"({"jsonrpc":"2.0","huysync":1,"id":6,"method":"output.mute","params":{"id":"spk9","muted":true}})");
    REQUIRE(other.find("a listener may only change their own headphones") != std::string::npos);
    const auto who = request(guest, R"({"jsonrpc":"2.0","huysync":1,"id":7,"method":"remote.status"})");
    REQUIRE(who.find(R"("caller":"listener")") != std::string::npos);
    REQUIRE(who.find(R"("output":"spk0")") != std::string::npos);
    REQUIRE(remote.revoke(invited->second.id).ok());
  }
  // The computer's own listener lists the device and revokes it.
  const auto devices = remote.devices();
  REQUIRE(devices.size() == 1);
  REQUIRE(devices[0].name == "Pixel");
  REQUIRE(remote.revoke(devices[0].id).ok());
  REQUIRE(status_of(request(auth, status)) == 401);
  server.stop();
}

namespace {
struct NoClients final : api::TransportSink {
  void on_open(api::ClientId) override {}
  void on_message(api::ClientId, std::string) override {}
  void on_close(api::ClientId) override {}
};
}  // namespace

TEST_CASE("remote_06_a_guest_speaker_gets_the_groups_sound_and_reports_back",
          "[webui][integration][remote][guest]") {
  util::SystemClock clock;
  util::FakeWallClock wall{1'800'000'000};
  std::uint32_t n = 0;
  api::RemoteAccess remote(clock, wall, nullptr, [&n](std::size_t bytes) {
    std::string out;
    for (std::size_t i = 0; i < bytes; ++i) out += static_cast<char>(++n * 53U);
    return out;
  });
  backends::webaudio::GuestSpeakers guests(clock);
  webui::HttpConfig hc = local_config();
  hc.remote_port = 0;
  hc.remote_bind = "127.0.0.1";
  hc.pair = [](std::string_view, std::string_view) -> Result<std::string> {
    return Error{ErrorCode::kPermission, "no"};
  };
  hc.authorise_device = [&remote](std::string_view t) -> std::optional<webui::DeviceGrant> {
    const auto d = remote.authorise(t);
    if (!d) return std::nullopt;
    return webui::DeviceGrant{d->id, d->name, d->scope};
  };
  hc.stream_attach =
      [&guests](const webui::DeviceGrant& g) -> std::shared_ptr<backends::webaudio::StreamEndpoint> {
    return guests.attach(g.id, g.name);
  };
  hc.device_revision = [&remote] { return remote.revision(); };
  webui::HttpTransport http(hc);
  NoClients sink;
  REQUIRE(http.start(sink).ok());
  const auto rp = http.remote_port();
  const std::string host = "127.0.0.1:" + std::to_string(rp);
  const auto upgrade = [&](const std::string& token) {
    return "GET /api/stream?token=" + token + " HTTP/1.1\r\nHost: " + host +
           "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
           "Sec-WebSocket-Version: 13\r\nOrigin: http://" +
           host + "\r\n\r\n";
  };
  // A listener's key does not open the stream; a speaker's does.
  const auto listener = remote.invite("listener:spk0", "Anna", std::chrono::hours(1));
  {
    Client c(rp);
    c.send(upgrade(listener->first));
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 403);
  }
  const auto speaker = remote.invite("speaker", "Kitchen phone", std::chrono::hours(1));
  Client c(rp);
  c.send(upgrade(speaker->first));
  REQUIRE(status_of(c.read_until("\r\n\r\n")) == 101);
  c.buffer().erase(0, c.buffer().find("\r\n\r\n") + 4);
  // The guest is an output now; what the engine writes to it reaches the phone as numbered blocks.
  REQUIRE(guests.enumerate().size() == 1);
  auto dev = guests.create(DeviceId{backends::webaudio::GuestSpeakers::device_id(speaker->second.id)});
  REQUIRE(dev);
  REQUIRE(dev->open(device::StreamRequest{}).ok());
  std::vector<float> frames(2 * 960, 0.5F);
  REQUIRE(*dev->write(frames) == 960);
  // Blocks go out as frames become ready, so under load the 960 frames may come in two; each block is
  // placed by its own first frame (seen once in 120 runs under ThreadSanitizer, 2026-11-24).
  std::size_t received = 0;
  int blocks = 0;
  for (int i = 0; i < 50 && received < 960; ++i) {
    c.pump(20ms);
    while (const auto block = c.ws_pop()) {
      REQUIRE(block->substr(0, 4) == "HSPK");
      REQUIRE(block->size() > backends::webaudio::kHeaderBytes);
      REQUIRE((block->size() - backends::webaudio::kHeaderBytes) % 4 == 0);
      received += (block->size() - backends::webaudio::kHeaderBytes) / 4;
      ++blocks;
    }
  }
  INFO(blocks << " blocks");
  REQUIRE(received == 960);
  // Clock pings are answered with this computer's time; play reports reach the output's timing.
  c.ws_send(R"({"t":"ping","c":5})");
  std::optional<std::string> pong;
  for (int i = 0; i < 50 && !pong; ++i) {
    c.pump(20ms);
    pong = c.ws_pop();
  }
  REQUIRE(pong);
  REQUIRE(pong->find(R"("t":"pong")") != std::string::npos);
  c.ws_send(R"({"t":"report","gen":1,"played":480,"at":)" +
            std::to_string(clock.now().time_since_epoch().count()) + R"(,"lat":0.0,"under":3})");
  bool reported = false;
  for (int i = 0; i < 50 && !reported; ++i) {
    c.pump(10ms);  // waits on the socket, bounded, while the transport's thread takes the report in
    reported = dev->timing().xruns == 3;
  }
  REQUIRE(reported);
  // Revoked: the stream is closed and the phone is no longer an output. (The reply to the ping wakes the
  // transport; it also checks every 10 ms while a guest streams.)
  REQUIRE(remote.revoke(speaker->second.id).ok());
  bool gone = false;
  for (int i = 0; i < 100 && !gone; ++i) {
    c.pump(10ms);
    gone = guests.enumerate().empty();
  }
  REQUIRE(gone);
  REQUIRE_FALSE(dev->write(frames).ok());
  http.stop();
}

TEST_CASE("remote_07_a_paired_phone_measures_with_its_microphone_and_a_guest_may_not",
          "[webui][integration][remote][seat]") {
  util::SystemClock clock;
  util::FakeWallClock wall{1'800'000'000};
  std::uint32_t n = 0;
  api::RemoteAccess remote(clock, wall, nullptr, [&n](std::size_t bytes) {
    std::string out;
    for (std::size_t i = 0; i < bytes; ++i) out += static_cast<char>(++n * 61U);
    return out;
  });
  backends::webaudio::PhoneMics mics(clock);
  webui::HttpConfig hc = local_config();
  hc.remote_port = 0;
  hc.remote_bind = "127.0.0.1";
  hc.pair = [&remote](std::string_view code, std::string_view name) { return remote.pair(code, name); };
  hc.authorise_device = [&remote](std::string_view t) -> std::optional<webui::DeviceGrant> {
    const auto d = remote.authorise(t);
    if (!d) return std::nullopt;
    return webui::DeviceGrant{d->id, d->name, d->scope};
  };
  hc.mic_attach = [&mics](const webui::DeviceGrant&) -> std::shared_ptr<backends::webaudio::StreamEndpoint> {
    return mics.attach();
  };
  webui::HttpTransport http(hc);
  NoClients sink;
  REQUIRE(http.start(sink).ok());
  const auto rp = http.remote_port();
  const std::string host = "127.0.0.1:" + std::to_string(rp);
  const auto upgrade = [&](const std::string& token) {
    return "GET /api/mic?token=" + token + " HTTP/1.1\r\nHost: " + host +
           "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
           "Sec-WebSocket-Version: 13\r\nOrigin: http://" +
           host + "\r\n\r\n";
  };
  // A guest's key does not open the microphone.
  const auto guest = remote.invite("speaker", "Anna", std::chrono::hours(1));
  {
    Client c(rp);
    c.send(upgrade(guest->first));
    REQUIRE(status_of(c.read_until("\r\n\r\n")) == 403);
  }
  const auto code = remote.begin_pairing().code;
  const auto token = remote.pair(code, "Sofa phone");
  REQUIRE(token.ok());
  Client c(rp);
  c.send(upgrade(*token));
  REQUIRE(status_of(c.read_until("\r\n\r\n")) == 101);
  c.buffer().erase(0, c.buffer().find("\r\n\r\n") + 4);
  bool listening = false;
  for (int i = 0; i < 100 && !listening; ++i) {
    c.pump(10ms);
    listening = mics.listening();
  }
  REQUIRE(listening);
  auto dev = mics.open();
  REQUIRE(dev);
  REQUIRE((*dev)->open(device::StreamRequest{}));
  // Two seconds of the phone's recording, sent as the browser does (a masked binary message per block).
  const auto now_ns = clock.now().time_since_epoch().count();
  for (int b = 0; b < 100; ++b) {
    const std::string block =
        backends::webaudio::pack_mic(now_ns + b * 20'000'000LL, std::vector<float>(960, 0.25F));
    std::string f;
    f.push_back(static_cast<char>(0x82));
    f.push_back(static_cast<char>(0x80 | 126));  // a 16-bit length: the shortest form, as the server requires
    f.push_back(static_cast<char>(block.size() >> 8));
    f.push_back(static_cast<char>(block.size() & 0xFF));
    const unsigned char mask[4] = {9, 8, 7, 6};
    f.append(reinterpret_cast<const char*>(mask), 4);
    for (std::size_t i = 0; i < block.size(); ++i) f.push_back(static_cast<char>(block[i] ^ mask[i % 4]));
    c.send(f);
  }
  std::vector<float> out(4800);
  std::size_t got = 0;
  for (int i = 0; i < 100 && got == 0; ++i) {
    const auto r = (*dev)->read(out, 20ms);  // waits on the clock for the transport's thread
    REQUIRE(r);
    got = r->frames;
  }
  REQUIRE(got > 0);
  REQUIRE(std::abs(out[0] - 0.25F) < 1e-3F);
  http.stop();
}

TEST_CASE("webui_01_the_build_default_serves_the_built_web_ui", "[webui][integration]") {
  // No folder given: the one configured at build time. It must hold the bundle a browser runs, not the
  // sources (a build directory from before the bundle moved served a blank page).
  webui::HttpConfig hc = local_config();
  hc.static_dir.clear();
  webui::HttpTransport http(hc);
  NoClients sink;
  REQUIRE(http.start(sink).ok());
  REQUIRE(http.serves_web_ui());
  for (const char* path : {"/", "/app.js", "/style.css"}) {
    INFO(path);
    REQUIRE(status_of(get(http.port(), path)) == 200);
  }
  REQUIRE(get(http.port(), "/").find("./app.js") != std::string::npos);
  http.stop();
}

TEST_CASE("webui_02_a_folder_without_the_bundle_says_so_instead_of_a_blank_page", "[webui][integration]") {
  const auto dir = std::filesystem::temp_directory_path() / ("huysync-webui-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  {
    std::ofstream(dir / "index.html") << "<script type=module src=./src/main.tsx></script>";
  }
  webui::HttpConfig hc = local_config();
  hc.static_dir = dir;
  webui::HttpTransport http(hc);
  NoClients sink;
  REQUIRE(http.start(sink).ok());
  REQUIRE_FALSE(http.serves_web_ui());
  const auto page = get(http.port(), "/");
  REQUIRE(status_of(page) == 503);
  REQUIRE(page.find("not built") != std::string::npos);
  http.stop();
  std::filesystem::remove_all(dir);
}
