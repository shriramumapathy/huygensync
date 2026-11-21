#include "http/http_parse.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using namespace huysync::webui;

namespace {
// A client frame: masked, as browsers send them.
std::string client_frame(WsOpcode op, std::string_view payload, bool fin = true) {
  std::string f;
  f.push_back(static_cast<char>((fin ? 0x80 : 0) | static_cast<int>(op)));
  const unsigned char mask[4] = {0x37, 0xfa, 0x21, 0x3d};
  if (payload.size() < 126) {
    f.push_back(static_cast<char>(0x80 | payload.size()));
  } else {
    f.push_back(static_cast<char>(0x80 | 126));
    f.push_back(static_cast<char>(payload.size() >> 8));
    f.push_back(static_cast<char>(payload.size() & 0xFF));
  }
  f.append(reinterpret_cast<const char*>(mask), 4);
  for (std::size_t i = 0; i < payload.size(); ++i) f.push_back(static_cast<char>(payload[i] ^ mask[i % 4]));
  return f;
}
}  // namespace

TEST_CASE("SHA-1, base64 and the RFC 6455 accept key", "[webui]") {
  const auto abc = sha1("abc");
  REQUIRE(base64(abc) == "qZk+NkcGgWq6PiVxeFDCbJzQ2J0=");
  REQUIRE(base64(sha1("")) == "2jmj7l5rSw0yVb/vlWAYkK/YBwk=");
  REQUIRE(websocket_accept("dGhlIHNhbXBsZSBub25jZQ==") == "s3pPLMBiTxaQ9kYGzzhZRbK+xOo=");
  const std::uint8_t one[1] = {'M'};
  REQUIRE(base64(one) == "TQ==");
}

TEST_CASE("HTTP request heads parse strictly", "[webui]") {
  auto r = parse_request_head(
      "GET /api/ws?token=abc&x=1 HTTP/1.1\r\nHost: 127.0.0.1:80\r\nUpgrade:  websocket \r\n\r\nrest");
  REQUIRE(r.ok());
  REQUIRE(r->has_value());
  REQUIRE((*r)->path == "/api/ws");
  REQUIRE(query_param((*r)->query, "token") == "abc");
  REQUIRE((*r)->header("upgrade") == "websocket");
  REQUIRE((*r)->head_bytes ==
          std::string_view(
              "GET /api/ws?token=abc&x=1 HTTP/1.1\r\nHost: 127.0.0.1:80\r\nUpgrade:  websocket \r\n\r\n")
              .size());
  REQUIRE_FALSE(parse_request_head("GET / HTTP/1.1\r\nHost: x")->has_value());  // incomplete
  REQUIRE_FALSE(parse_request_head("BAD\r\n\r\n").ok());
  REQUIRE_FALSE(parse_request_head("GET relative HTTP/1.1\r\n\r\n").ok());
  REQUIRE_FALSE(parse_request_head("GET / SPDY/3\r\n\r\n").ok());
  REQUIRE_FALSE(parse_request_head("GET / HTTP/1.1\r\nno colon\r\n\r\n").ok());
  REQUIRE_FALSE(parse_request_head(std::string(kMaxHeadBytes + 10, 'a')).ok());
}

TEST_CASE("only this server is an allowed origin", "[webui]") {
  REQUIRE(origin_allowed("http://127.0.0.1:8080", 8080));
  REQUIRE(origin_allowed("http://localhost:8080", 8080));
  REQUIRE_FALSE(origin_allowed("http://127.0.0.1:8081", 8080));
  REQUIRE_FALSE(origin_allowed("https://evil.example", 8080));
  REQUIRE_FALSE(origin_allowed("http://127.0.0.1:8080.evil.example", 8080));
  REQUIRE_FALSE(origin_allowed("null", 8080));
}

TEST_CASE("WebSocket frames encode and decode, fragmented or not", "[webui]") {
  REQUIRE(ws_frame(WsOpcode::kText, "hi") == std::string("\x81\x02hi", 4));
  REQUIRE(ws_frame(WsOpcode::kText, std::string(300, 'x')).substr(0, 4) ==
          std::string("\x81\x7e\x01\x2c", 4));
  WsDecoder d;
  std::string buf = client_frame(WsOpcode::kText, "hel", false) +
                    client_frame(WsOpcode::kContinuation, "lo") + client_frame(WsOpcode::kPing, "p") +
                    client_frame(WsOpcode::kText, std::string(200, 'z'));
  std::string partial = buf.substr(0, 5);
  auto m = d.feed(partial);  // incomplete: nothing yet
  REQUIRE(m.ok());
  REQUIRE(m->empty());
  partial += buf.substr(5);
  m = d.feed(partial);
  REQUIRE(m.ok());
  REQUIRE(m->size() == 3);
  REQUIRE((*m)[0].payload == "hello");
  REQUIRE((*m)[1].opcode == WsOpcode::kPing);
  REQUIRE((*m)[2].payload.size() == 200);
  REQUIRE(partial.empty());

  std::string unmasked = "\x81\x02hi";
  REQUIRE_FALSE(WsDecoder{}.feed(unmasked).ok());
  std::string binary = client_frame(WsOpcode::kBinary, "x");
  std::string binary2 = binary;
  REQUIRE_FALSE(WsDecoder{}.feed(binary).ok());
  // Only a phone's microphone connection takes binary messages, and they stay binary.
  WsDecoder mic;
  mic.accept_binary();
  const auto got = mic.feed(binary2);
  REQUIRE(got.ok());
  REQUIRE(got->size() == 1);
  REQUIRE((*got)[0].opcode == WsOpcode::kBinary);
  REQUIRE((*got)[0].payload == "x");
  std::string stray = client_frame(WsOpcode::kContinuation, "x");
  REQUIRE_FALSE(WsDecoder{}.feed(stray).ok());
}
