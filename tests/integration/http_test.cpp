#include <catch2/catch_test_macros.hpp>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "http/http_transport.hpp"
#include "posix/unique_fd.hpp"
#include "support/api_harness.hpp"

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
  webui::HttpTransport t(webui::HttpConfig{"0.0.0.0", 0, {}, {}});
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
  webui::HttpTransport http(
      webui::HttpConfig{"127.0.0.1", 0, std::string(HUYSYNC_TEST_WEBUI_DIR), std::string(64, 'f')});
  api::ApiServer server(rig.engine(), rig.clock(), s, cfg);
  server.add_transport(http);
  REQUIRE(server.start().ok());
  rig.start();
  const auto port = http.port();
  const std::string token(64, 'f');

  // Static files: served, typed, and referencing only local assets.
  for (const char* path : {"/", "/app.js", "/style.css", "/favicon.svg"}) {
    const auto r = get(port, path);
    INFO(path);
    REQUIRE(status_of(r) == 200);
    REQUIRE(r.find("Content-Security-Policy: default-src 'self'") != std::string::npos);
    REQUIRE(r.find("X-Content-Type-Options: nosniff") != std::string::npos);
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
