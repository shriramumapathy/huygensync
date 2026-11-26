#include "http_client.hpp"

#include <array>
#include <chrono>

#include "net/net.hpp"
#include "upnp_logic.hpp"

namespace huysync::backends::upnp {

namespace {

int left_ms(util::Clock& clock, TimePoint end) {
  return static_cast<int>(std::max<std::int64_t>(
      0, std::chrono::duration_cast<std::chrono::milliseconds>(end - clock.now()).count()));
}

bool wait(util::Clock& clock, const net::Socket& fd, bool write, TimePoint end) {
  std::array<net::PollEntry, 1> p{{{fd.get(), !write, write}}};
  return net::poll(p, left_ms(clock, end)) > 0;
}

// Undoes chunked transfer coding; nullopt when it is malformed.
std::optional<std::string> dechunk(std::string_view s) {
  std::string out;
  for (;;) {
    const auto eol = s.find("\r\n");
    if (eol == std::string_view::npos) return std::nullopt;
    std::size_t n = 0;
    for (char c : s.substr(0, eol)) {
      if (c == ';') break;
      const int d = c >= '0' && c <= '9'   ? c - '0'
                    : c >= 'a' && c <= 'f' ? c - 'a' + 10
                    : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                           : -1;
      if (d < 0) return std::nullopt;
      n = n * 16 + static_cast<std::size_t>(d);
      if (n > (1U << 24)) return std::nullopt;
    }
    s.remove_prefix(eol + 2);
    if (n == 0) return out;
    if (s.size() < n + 2) return std::nullopt;
    out.append(s.substr(0, n));
    s.remove_prefix(n + 2);
  }
}

}  // namespace

Result<HttpReply> http_request(util::Clock& clock, const std::string& method, const std::string& url,
                               const std::vector<std::pair<std::string, std::string>>& headers,
                               const std::string& body, int timeout_ms, std::size_t max_bytes) {
  const auto u = parse_http_url(url);
  if (!u) return Error{ErrorCode::kInvalidArgument, "not an http:// address"};
  const TimePoint end = clock.now() + std::chrono::milliseconds(timeout_ms);
  if (u->port <= 0 || u->port > 65535)
    return Error{ErrorCode::kInvalidArgument, "not a port: " + std::to_string(u->port)};
  auto connected = net::connect_tcp(u->host, static_cast<std::uint16_t>(u->port), left_ms(clock, end));
  if (!connected) {
    if (connected.error().code == ErrorCode::kTimeout)
      return Error{ErrorCode::kTimeout, u->host + " did not answer"};
    return Error{ErrorCode::kUnavailable, connected.error().code == ErrorCode::kNotFound
                                              ? "cannot find " + u->host
                                              : "cannot reach " + u->host};
  }
  const net::Socket fd = std::move(*connected);

  std::string req = method + " " + u->path + " HTTP/1.1\r\nHost: " + u->host + ":" + std::to_string(u->port) +
                    "\r\nConnection: close\r\nUser-Agent: HuygenSync\r\n";
  for (const auto& [k, v] : headers) req += k + ": " + v + "\r\n";
  if (!body.empty() || method == "POST") req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  req += "\r\n" + body;
  std::size_t sent = 0;
  while (sent < req.size()) {
    if (!wait(clock, fd, true, end)) return Error{ErrorCode::kTimeout, u->host + " did not take the request"};
    const auto w = net::send_some(fd, {req.data() + sent, req.size() - sent});
    if (w.state == net::Io::kWouldBlock) continue;
    if (w.state != net::Io::kOk) return Error{ErrorCode::kIo, "the connection to " + u->host + " broke"};
    sent += w.n;
  }
  std::string in;
  for (;;) {
    if (in.size() > max_bytes) return Error{ErrorCode::kOutOfRange, u->host + " answered too much"};
    if (!wait(clock, fd, false, end)) return Error{ErrorCode::kTimeout, u->host + " did not answer in time"};
    char buf[8192];
    const auto r = net::recv_some(fd, buf);
    if (r.state == net::Io::kWouldBlock) continue;
    if (r.state == net::Io::kError) return Error{ErrorCode::kIo, "the connection to " + u->host + " broke"};
    if (r.state == net::Io::kClosed) break;
    in.append(buf, r.n);
    // Done early when Content-Length says so (some devices keep the connection open regardless).
    const auto he = in.find("\r\n\r\n");
    if (he != std::string::npos) {
      if (const auto cl = ssdp_header(std::string_view(in).substr(0, he), "Content-Length")) {
        std::size_t want = 0;
        try {
          want = static_cast<std::size_t>(std::stoul(*cl));
        } catch (...) {
          want = 0;
        }
        if (want > 0 && in.size() >= he + 4 + want) break;
      }
    }
  }
  const auto he = in.find("\r\n\r\n");
  if (in.size() < 12 || he == std::string::npos)
    return Error{ErrorCode::kIo, u->host + " sent no HTTP answer"};
  HttpReply r;
  try {
    r.status = std::stoi(in.substr(9, 3));
  } catch (...) {
    return Error{ErrorCode::kIo, u->host + " sent no HTTP answer"};
  }
  r.head = in.substr(0, he);
  r.body = in.substr(he + 4);
  if (const auto te = ssdp_header(r.head, "Transfer-Encoding");
      te && te->find("chunked") != std::string::npos) {
    auto d = dechunk(r.body);
    if (!d) return Error{ErrorCode::kIo, u->host + " sent a broken answer"};
    r.body = std::move(*d);
  } else if (const auto cl = ssdp_header(r.head, "Content-Length")) {
    try {
      const auto want = static_cast<std::size_t>(std::stoul(*cl));
      if (r.body.size() > want) r.body.resize(want);
    } catch (...) {
    }
  }
  return r;
}

}  // namespace huysync::backends::upnp
