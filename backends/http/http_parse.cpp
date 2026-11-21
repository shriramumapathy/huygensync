#include "http_parse.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace huysync::webui {

std::string HttpRequest::header(std::string_view name) const {
  const auto it = headers.find(std::string(name));
  return it == headers.end() ? std::string() : it->second;
}

Result<std::optional<HttpRequest>> parse_request_head(std::string_view b) {
  const auto end = b.find("\r\n\r\n");
  if (end == std::string_view::npos) {
    if (b.size() > kMaxHeadBytes) return Error{ErrorCode::kOutOfRange, "request head too large"};
    return std::optional<HttpRequest>{};
  }
  if (end + 4 > kMaxHeadBytes) return Error{ErrorCode::kOutOfRange, "request head too large"};
  HttpRequest r;
  r.head_bytes = end + 4;
  std::string_view head = b.substr(0, end);
  const auto line_end = head.find("\r\n");
  const std::string_view line = head.substr(0, line_end);
  const auto sp1 = line.find(' ');
  const auto sp2 = line.rfind(' ');
  if (sp1 == std::string_view::npos || sp2 == sp1) return Error{ErrorCode::kParse, "bad request line"};
  r.method = line.substr(0, sp1);
  const std::string_view target = line.substr(sp1 + 1, sp2 - sp1 - 1);
  if (line.substr(sp2 + 1) != "HTTP/1.1" && line.substr(sp2 + 1) != "HTTP/1.0") {
    return Error{ErrorCode::kParse, "unsupported HTTP version"};
  }
  if (target.empty() || target.front() != '/') return Error{ErrorCode::kParse, "bad request target"};
  const auto q = target.find('?');
  r.path = target.substr(0, q);
  if (q != std::string_view::npos) r.query = target.substr(q + 1);
  head = line_end == std::string_view::npos ? std::string_view{} : head.substr(line_end + 2);
  while (!head.empty()) {
    const auto e = head.find("\r\n");
    const std::string_view h = head.substr(0, e);
    head = e == std::string_view::npos ? std::string_view{} : head.substr(e + 2);
    const auto colon = h.find(':');
    if (colon == std::string_view::npos || colon == 0) return Error{ErrorCode::kParse, "bad header"};
    std::string name(h.substr(0, colon));
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::string_view value = h.substr(colon + 1);
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == ' ' || value.back() == '\t')) value.remove_suffix(1);
    if (r.headers.size() > 64) return Error{ErrorCode::kOutOfRange, "too many headers"};
    r.headers[name] = std::string(value);
  }
  return std::optional<HttpRequest>(std::move(r));
}

std::optional<std::string> query_param(std::string_view query, std::string_view name) {
  while (!query.empty()) {
    const auto amp = query.find('&');
    const auto part = query.substr(0, amp);
    const auto eq = part.find('=');
    if (part.substr(0, eq) == name && eq != std::string_view::npos) return std::string(part.substr(eq + 1));
    query = amp == std::string_view::npos ? std::string_view{} : query.substr(amp + 1);
  }
  return std::nullopt;
}

std::array<std::uint8_t, 20> sha1(std::string_view data) {
  std::uint32_t h[5] = {0x67452301U, 0xEFCDAB89U, 0x98BADCFEU, 0x10325476U, 0xC3D2E1F0U};
  std::string msg(data);
  const std::uint64_t bits = static_cast<std::uint64_t>(data.size()) * 8U;
  msg.push_back(static_cast<char>(0x80));
  while (msg.size() % 64 != 56) msg.push_back('\0');
  for (int i = 7; i >= 0; --i) msg.push_back(static_cast<char>((bits >> (8 * i)) & 0xFFU));
  auto rol = [](std::uint32_t x, int n) { return (x << n) | (x >> (32 - n)); };
  for (std::size_t chunk = 0; chunk < msg.size(); chunk += 64) {
    std::uint32_t w[80];
    for (int i = 0; i < 16; ++i) {
      const auto* p =
          reinterpret_cast<const unsigned char*>(msg.data() + chunk + static_cast<std::size_t>(4 * i));
      w[i] = (static_cast<std::uint32_t>(p[0]) << 24) | (static_cast<std::uint32_t>(p[1]) << 16) |
             (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
    }
    for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    std::uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int i = 0; i < 80; ++i) {
      std::uint32_t f = 0;
      std::uint32_t k = 0;
      if (i < 20) {
        f = (b & c) | (~b & d);
        k = 0x5A827999U;
      } else if (i < 40) {
        f = b ^ c ^ d;
        k = 0x6ED9EBA1U;
      } else if (i < 60) {
        f = (b & c) | (b & d) | (c & d);
        k = 0x8F1BBCDCU;
      } else {
        f = b ^ c ^ d;
        k = 0xCA62C1D6U;
      }
      const std::uint32_t t = rol(a, 5) + f + e + k + w[i];
      e = d;
      d = c;
      c = rol(b, 30);
      b = a;
      a = t;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
  }
  std::array<std::uint8_t, 20> out{};
  for (int i = 0; i < 5; ++i) {
    for (int j = 0; j < 4; ++j)
      out[static_cast<std::size_t>(4 * i + j)] = static_cast<std::uint8_t>(h[i] >> (24 - 8 * j));
  }
  return out;
}

std::string base64(std::span<const std::uint8_t> d) {
  static constexpr char kT[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  std::size_t i = 0;
  for (; i + 2 < d.size(); i += 3) {
    const std::uint32_t v =
        (static_cast<std::uint32_t>(d[i]) << 16) | (static_cast<std::uint32_t>(d[i + 1]) << 8) | d[i + 2];
    out += kT[(v >> 18) & 63];
    out += kT[(v >> 12) & 63];
    out += kT[(v >> 6) & 63];
    out += kT[v & 63];
  }
  if (i < d.size()) {
    std::uint32_t v = static_cast<std::uint32_t>(d[i]) << 16;
    if (i + 1 < d.size()) v |= static_cast<std::uint32_t>(d[i + 1]) << 8;
    out += kT[(v >> 18) & 63];
    out += kT[(v >> 12) & 63];
    out += i + 1 < d.size() ? kT[(v >> 6) & 63] : '=';
    out += '=';
  }
  return out;
}

std::string websocket_accept(std::string_view key) {
  const auto digest = sha1(std::string(key) + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
  return base64(digest);
}

bool origin_allowed(std::string_view origin, std::uint16_t port) {
  const std::string p = ":" + std::to_string(port);
  return origin == "http://127.0.0.1" + p || origin == "http://localhost" + p;
}

std::string ws_frame(WsOpcode op, std::string_view payload) {
  std::string f;
  f.push_back(static_cast<char>(0x80U | static_cast<unsigned>(op)));
  const std::size_t n = payload.size();
  if (n < 126) {
    f.push_back(static_cast<char>(n));
  } else if (n <= 0xFFFF) {
    f.push_back(126);
    f.push_back(static_cast<char>((n >> 8) & 0xFF));
    f.push_back(static_cast<char>(n & 0xFF));
  } else {
    f.push_back(127);
    for (int i = 7; i >= 0; --i)
      f.push_back(static_cast<char>((static_cast<std::uint64_t>(n) >> (8 * i)) & 0xFF));
  }
  f.append(payload);
  return f;
}

Result<std::vector<WsMessage>> WsDecoder::feed(std::string& b) {
  std::vector<WsMessage> out;
  for (;;) {
    if (b.size() < 2) break;
    const auto b0 = static_cast<unsigned char>(b[0]);
    const auto b1 = static_cast<unsigned char>(b[1]);
    if ((b0 & 0x70U) != 0) return Error{ErrorCode::kParse, "reserved bits set"};
    if ((b1 & 0x80U) == 0) return Error{ErrorCode::kParse, "client frames must be masked"};
    const bool fin = (b0 & 0x80U) != 0;
    const auto op = static_cast<WsOpcode>(b0 & 0x0FU);
    std::uint64_t len = b1 & 0x7FU;
    std::size_t at = 2;
    if (len == 126) {
      if (b.size() < 4) break;
      len = (static_cast<std::uint64_t>(static_cast<unsigned char>(b[2])) << 8) |
            static_cast<unsigned char>(b[3]);
      at = 4;
    } else if (len == 127) {
      if (b.size() < 10) break;
      len = 0;
      for (int i = 0; i < 8; ++i)
        len = (len << 8) | static_cast<unsigned char>(b[static_cast<std::size_t>(2 + i)]);
      at = 10;
    }
    if (len > kMaxBodyBytes) return Error{ErrorCode::kOutOfRange, "frame too large"};
    if (b.size() < at + 4 + len) break;
    const unsigned char* mask = reinterpret_cast<const unsigned char*>(b.data() + at);
    std::string payload(b.substr(at + 4, static_cast<std::size_t>(len)));
    for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<char>(payload[i] ^ mask[i % 4]);
    b.erase(0, at + 4 + static_cast<std::size_t>(len));
    const bool control = (static_cast<unsigned>(op) & 0x8U) != 0;
    if (control) {
      if (!fin || payload.size() > 125) return Error{ErrorCode::kParse, "bad control frame"};
      out.push_back({op, std::move(payload)});
      continue;
    }
    if (op == WsOpcode::kBinary && !binary_)
      return Error{ErrorCode::kUnsupported, "binary messages are not used"};
    if (op == WsOpcode::kContinuation) {
      if (!in_fragment_) return Error{ErrorCode::kParse, "unexpected continuation"};
    } else {
      if (in_fragment_) return Error{ErrorCode::kParse, "new message inside a fragmented one"};
      partial_.clear();
      partial_op_ = op;
    }
    partial_ += payload;
    if (partial_.size() > kMaxBodyBytes) return Error{ErrorCode::kOutOfRange, "message too large"};
    in_fragment_ = !fin;
    if (fin) out.push_back({partial_op_, std::move(partial_)});
  }
  return out;
}

}  // namespace huysync::webui
