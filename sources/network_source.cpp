#include "network_source.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

namespace huysync::sources {
namespace {

Error sys_error(const char* what) {
  return Error{ErrorCode::kIo, std::string(what) + ": " + std::strerror(errno)};
}

bool is_loopback(const std::string& addr) { return addr == "127.0.0.1" || addr == "localhost"; }

}  // namespace

Result<std::unique_ptr<NetworkSource>> NetworkSource::listen(const NetworkSourceConfig& config) {
  if (!is_loopback(config.bind) && !config.allow_remote) {
    return Error{ErrorCode::kPermission, "binding outside localhost needs allow_remote"};
  }
  if (auto v = timeline::validate(config.format); !v) return v.error();
  std::unique_ptr<NetworkSource> s(new NetworkSource());
  s->config_ = config;
  s->listen_.reset(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  if (!s->listen_.valid()) return sys_error("socket");
  const int one = 1;
  ::setsockopt(s->listen_.get(), SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(config.port);
  const std::string host = config.bind == "localhost" ? "127.0.0.1" : config.bind;
  if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
    return Error{ErrorCode::kInvalidArgument, "bind must be an IPv4 address"};
  }
  if (::bind(s->listen_.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
    return sys_error("bind");
  if (::listen(s->listen_.get(), 4) != 0) return sys_error("listen");
  socklen_t len = sizeof(addr);
  ::getsockname(s->listen_.get(), reinterpret_cast<sockaddr*>(&addr), &len);
  s->port_ = ntohs(addr.sin_port);
  s->wake_.reset(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
  s->info_.name = "network:" + std::to_string(s->port_);
  s->info_.format = config.format;
  s->info_.clock = source::SourceClock::kLive;
  return s;
}

void NetworkSource::interrupt() noexcept {
  const std::uint64_t one = 1;
  [[maybe_unused]] const auto n = ::write(wake_.get(), &one, sizeof(one));
}

void NetworkSource::drop_client() noexcept {
  client_.reset();
  parser_ = FrameParser{};
  authenticated_ = false;
}

void NetworkSource::accept_pending() noexcept {
  for (;;) {
    backends::posix::UniqueFd fd(::accept4(listen_.get(), nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
    if (!fd.valid()) return;
    if (client_.valid()) {
      ++rejected_;  // one sender at a time
      continue;
    }
    client_ = std::move(fd);
  }
}

void NetworkSource::receive() noexcept {
  std::byte buf[8192];
  for (;;) {
    const ssize_t n = ::recv(client_.get(), buf, sizeof(buf), 0);
    if (n == 0) {
      drop_client();  // the sender hung up: wait for the next one
      return;
    }
    if (n < 0) {
      if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) drop_client();
      return;
    }
    std::vector<std::byte> payload;
    if (!parser_.feed(std::span<const std::byte>(buf, static_cast<std::size_t>(n)), payload)) {
      ++rejected_;
      drop_client();
      return;
    }
    if (!authenticated_ && parser_.header()) {
      const auto& h = *parser_.header();
      if (!token_equal(h.token, config_.token) || !(h.format == config_.format)) {
        ++rejected_;
        drop_client();
        return;
      }
      authenticated_ = true;
    }
    if (authenticated_) pending_.insert(pending_.end(), payload.begin(), payload.end());
    if (pending_.size() - pending_off_ > (8U << 20)) {  // a sender far ahead of playback is cut off
      drop_client();
      return;
    }
  }
}

Result<source::SourceRead> NetworkSource::read(std::span<std::byte> dst, Duration timeout) {
  source::SourceRead r;
  if (pending_off_ >= pending_.size()) {
    pending_.clear();
    pending_off_ = 0;
    pollfd fds[3] = {{listen_.get(), POLLIN, 0}, {wake_.get(), POLLIN, 0}, {client_.get(), POLLIN, 0}};
    const nfds_t n = client_.valid() ? 3 : 2;
    const auto ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count());
    if (::poll(fds, n, ms) < 0 && errno != EINTR) return sys_error("poll");
    if ((fds[1].revents & POLLIN) != 0) {
      std::uint64_t v = 0;
      [[maybe_unused]] const auto x = ::read(wake_.get(), &v, sizeof(v));
    }
    if ((fds[0].revents & POLLIN) != 0) accept_pending();
    if (client_.valid()) receive();
  }
  const std::size_t take = std::min(dst.size(), pending_.size() - pending_off_);
  if (take > 0) std::memcpy(dst.data(), pending_.data() + pending_off_, take);
  pending_off_ += take;
  r.bytes = take;
  return r;
}

Result<NetworkSender> NetworkSender::connect(const std::string& host, std::uint16_t port) {
  backends::posix::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd.valid()) return sys_error("socket");
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1)
    return Error{ErrorCode::kInvalidArgument, "bad host"};
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
    return sys_error("connect");
  const int one = 1;
  ::setsockopt(fd.get(), IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
  return NetworkSender(std::move(fd));
}

Status NetworkSender::send_raw(std::span<const std::byte> bytes) {
  std::size_t off = 0;
  while (off < bytes.size()) {
    const ssize_t n = ::send(fd_.get(), bytes.data() + off, bytes.size() - off, MSG_NOSIGNAL);
    if (n < 0) {
      if (errno == EINTR) continue;
      return sys_error("send");
    }
    off += static_cast<std::size_t>(n);
  }
  return ok_status();
}

Status NetworkSender::send_header(const timeline::AudioFormat& f, const Token& t) {
  return send_raw(encode_header(f, t));
}

Status NetworkSender::send_block(std::span<const std::byte> payload) {
  return send_raw(encode_block(payload));
}

bool NetworkSender::closed_by_peer() {
  pollfd p{fd_.get(), POLLIN, 0};
  if (::poll(&p, 1, 2000) <= 0) return false;
  std::byte b;
  return ::recv(fd_.get(), &b, 1, MSG_DONTWAIT) == 0;
}

}  // namespace huysync::sources
