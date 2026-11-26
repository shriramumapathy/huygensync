#include "http_client.hpp"

#include <cerrno>
#include <chrono>

#include <netdb.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "posix/unique_fd.hpp"
#include "upnp_logic.hpp"

namespace huysync::backends::upnp {

namespace {

int left_ms(util::Clock& clock, TimePoint end) {
  return static_cast<int>(std::max<std::int64_t>(
      0, std::chrono::duration_cast<std::chrono::milliseconds>(end - clock.now()).count()));
}

bool wait(util::Clock& clock, int fd, short ev, TimePoint end) {
  for (;;) {
    pollfd p{fd, ev, 0};
    const int r = ::poll(&p, 1, left_ms(clock, end));
    if (r > 0) return true;
    if (r == 0 || errno != EINTR) return false;
  }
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
  addrinfo hints{};
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  if (::getaddrinfo(u->host.c_str(), std::to_string(u->port).c_str(), &hints, &res) != 0 || res == nullptr)
    return Error{ErrorCode::kUnavailable, "cannot find " + u->host};
  posix::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  const int c = fd.valid() ? ::connect(fd.get(), res->ai_addr, res->ai_addrlen) : -1;
  ::freeaddrinfo(res);
  if (!fd.valid() || (c != 0 && errno != EINPROGRESS))
    return Error{ErrorCode::kUnavailable, "cannot reach " + u->host};
  if (!wait(clock, fd.get(), POLLOUT, end)) return Error{ErrorCode::kTimeout, u->host + " did not answer"};
  int err = 0;
  socklen_t len = sizeof(err);
  ::getsockopt(fd.get(), SOL_SOCKET, SO_ERROR, &err, &len);
  if (err != 0) return Error{ErrorCode::kUnavailable, "cannot reach " + u->host};

  std::string req = method + " " + u->path + " HTTP/1.1\r\nHost: " + u->host + ":" + std::to_string(u->port) +
                    "\r\nConnection: close\r\nUser-Agent: HuygenSync\r\n";
  for (const auto& [k, v] : headers) req += k + ": " + v + "\r\n";
  if (!body.empty() || method == "POST") req += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  req += "\r\n" + body;
  std::size_t sent = 0;
  while (sent < req.size()) {
    if (!wait(clock, fd.get(), POLLOUT, end))
      return Error{ErrorCode::kTimeout, u->host + " did not take the request"};
    const ssize_t n = ::send(fd.get(), req.data() + sent, req.size() - sent, MSG_NOSIGNAL);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (n <= 0) return Error{ErrorCode::kIo, "the connection to " + u->host + " broke"};
    sent += static_cast<std::size_t>(n);
  }
  std::string in;
  for (;;) {
    if (in.size() > max_bytes) return Error{ErrorCode::kOutOfRange, u->host + " answered too much"};
    if (!wait(clock, fd.get(), POLLIN, end))
      return Error{ErrorCode::kTimeout, u->host + " did not answer in time"};
    char buf[8192];
    const ssize_t n = ::recv(fd.get(), buf, sizeof(buf), 0);
    if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (n < 0) return Error{ErrorCode::kIo, "the connection to " + u->host + " broke"};
    if (n == 0) break;
    in.append(buf, static_cast<std::size_t>(n));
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
