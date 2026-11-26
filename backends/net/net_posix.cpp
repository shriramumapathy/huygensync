// net.hpp on Linux and other Unix: BSD sockets, poll(2), an eventfd for the Waker.
#include <cerrno>
#include <cstring>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net.hpp"

namespace huysync::backends::net {
namespace {

int fd(Handle h) { return static_cast<int>(h); }

Error io_error(const char* what) { return Error{ErrorCode::kIo, std::string(what) + ": " + last_error()}; }

bool parse_ipv4(std::string_view ipv4, in_addr& out) {
  const std::string s(ipv4);
  return ::inet_pton(AF_INET, s.c_str(), &out) == 1;
}

std::string text_of(const in_addr& a) {
  char buf[INET_ADDRSTRLEN] = {};
  return ::inet_ntop(AF_INET, &a, buf, sizeof(buf)) != nullptr ? std::string(buf) : std::string();
}

IoResult io_result(ssize_t n) {
  if (n > 0) return {Io::kOk, static_cast<std::size_t>(n)};
  if (n == 0) return {Io::kClosed, 0};
  if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return {Io::kWouldBlock, 0};
  return {Io::kError, 0};
}

}  // namespace

void Socket::reset(Handle h) noexcept {
  if (h_ != kInvalid) ::close(fd(h_));
  h_ = h;
}

void startup() {}

std::string last_error() { return std::strerror(errno); }

Result<Socket> listen_tcp(std::string_view ipv4, std::uint16_t port, int backlog) {
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (!parse_ipv4(ipv4, addr.sin_addr)) return Error{ErrorCode::kInvalidArgument, "not an IPv4 address"};
  Socket s(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  if (!s.valid()) return io_error("socket");
  const int one = 1;
  ::setsockopt(fd(s.get()), SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  if (::bind(fd(s.get()), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
    return io_error("bind");
  if (::listen(fd(s.get()), backlog) != 0) return io_error("listen");
  return s;
}

std::uint16_t local_port(const Socket& s) {
  sockaddr_in addr{};
  socklen_t len = sizeof(addr);
  if (::getsockname(fd(s.get()), reinterpret_cast<sockaddr*>(&addr), &len) != 0) return 0;
  return ntohs(addr.sin_port);
}

std::string local_address(const Socket& s) {
  sockaddr_in addr{};
  socklen_t len = sizeof(addr);
  if (::getsockname(fd(s.get()), reinterpret_cast<sockaddr*>(&addr), &len) != 0) return {};
  return text_of(addr.sin_addr);
}

std::optional<Accepted> accept(const Socket& listener) {
  sockaddr_in peer{};
  socklen_t len = sizeof(peer);
  Socket s(
      ::accept4(fd(listener.get()), reinterpret_cast<sockaddr*>(&peer), &len, SOCK_CLOEXEC | SOCK_NONBLOCK));
  if (!s.valid()) return std::nullopt;
  Accepted a;
  a.peer = text_of(peer.sin_addr);
  a.port = ntohs(peer.sin_port);
  a.socket = std::move(s);
  return a;
}

// Every address the name has (IPv4 and IPv6), in the order the resolver gives, until one answers.
Result<Socket> connect_tcp(std::string_view host, std::uint16_t port, int timeout_ms) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* found = nullptr;
  const std::string h(host);
  const std::string p = std::to_string(port);
  if (::getaddrinfo(h.c_str(), p.c_str(), &hints, &found) != 0 || found == nullptr)
    return Error{ErrorCode::kNotFound, "cannot find " + h};
  Error last{ErrorCode::kDisconnected, "cannot reach " + h + ":" + p};
  for (const addrinfo* a = found; a != nullptr; a = a->ai_next) {
    Socket s(::socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, a->ai_protocol));
    if (!s.valid()) continue;
    const int r = ::connect(fd(s.get()), a->ai_addr, a->ai_addrlen);
    if (r != 0 && errno != EINPROGRESS) {
      last = io_error("connect");
      continue;
    }
    if (r != 0) {
      pollfd w{fd(s.get()), POLLOUT, 0};
      if (::poll(&w, 1, timeout_ms) <= 0) {
        last = Error{ErrorCode::kTimeout, "connecting to " + h + " timed out"};
        continue;
      }
      int err = 0;
      socklen_t len = sizeof(err);
      ::getsockopt(fd(s.get()), SOL_SOCKET, SO_ERROR, &err, &len);
      if (err != 0) {
        last = Error{ErrorCode::kDisconnected, std::string("connect: ") + std::strerror(err)};
        continue;
      }
    }
    const int one = 1;
    ::setsockopt(fd(s.get()), IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    ::freeaddrinfo(found);
    return s;
  }
  ::freeaddrinfo(found);
  return last;
}

IoResult send_some(Handle h, std::span<const char> data) {
  return io_result(::send(fd(h), data.data(), data.size(), MSG_NOSIGNAL));
}

IoResult recv_some(Handle h, std::span<char> into, bool peek) {
  return io_result(::recv(fd(h), into.data(), into.size(), peek ? MSG_PEEK : 0));
}

void shutdown_send(const Socket& s) { ::shutdown(fd(s.get()), SHUT_WR); }

Result<Socket> udp_socket(std::string_view ipv4, std::uint16_t port, bool reuse) {
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (!parse_ipv4(ipv4, addr.sin_addr)) return Error{ErrorCode::kInvalidArgument, "not an IPv4 address"};
  Socket s(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  if (!s.valid()) return io_error("socket");
  if (reuse) {
    const int one = 1;
    ::setsockopt(fd(s.get()), SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
#ifdef SO_REUSEPORT
    ::setsockopt(fd(s.get()), SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
#endif
  }
  if (::bind(fd(s.get()), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
    return io_error("bind");
  return s;
}

Status join_multicast(const Socket& s, std::string_view group, std::string_view interface_ipv4, int ttl) {
  ip_mreq m{};
  if (!parse_ipv4(group, m.imr_multiaddr) || !parse_ipv4(interface_ipv4, m.imr_interface))
    return Error{ErrorCode::kInvalidArgument, "not an IPv4 address"};
  if (::setsockopt(fd(s.get()), IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof(m)) != 0)
    return io_error("join group");
  const auto t = static_cast<unsigned char>(ttl);
  ::setsockopt(fd(s.get()), IPPROTO_IP, IP_MULTICAST_TTL, &t, sizeof(t));
  return ok_status();
}

void set_multicast_ttl(const Socket& s, int ttl) {
  const auto t = static_cast<unsigned char>(ttl);
  ::setsockopt(fd(s.get()), IPPROTO_IP, IP_MULTICAST_TTL, &t, sizeof(t));
}

IoResult send_to(const Socket& s, std::span<const char> data, std::string_view ipv4, std::uint16_t port) {
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(port);
  if (!parse_ipv4(ipv4, to.sin_addr)) return {Io::kError, 0};
  return io_result(::sendto(fd(s.get()), data.data(), data.size(), MSG_NOSIGNAL,
                            reinterpret_cast<const sockaddr*>(&to), sizeof(to)));
}

IoResult recv_from(const Socket& s, std::span<char> into, From& from) {
  sockaddr_in peer{};
  socklen_t len = sizeof(peer);
  const ssize_t n =
      ::recvfrom(fd(s.get()), into.data(), into.size(), 0, reinterpret_cast<sockaddr*>(&peer), &len);
  if (n >= 0) {
    from.address = text_of(peer.sin_addr);
    from.port = ntohs(peer.sin_port);
    return {Io::kOk, static_cast<std::size_t>(n)};  // an empty datagram is a datagram, not an end
  }
  return io_result(n);
}

int poll(std::span<PollEntry> entries, int timeout_ms) {
  std::vector<pollfd> fds(entries.size());
  for (std::size_t i = 0; i < entries.size(); ++i) {
    fds[i].fd = fd(entries[i].handle);
    fds[i].events =
        static_cast<short>((entries[i].want_read ? POLLIN : 0) | (entries[i].want_write ? POLLOUT : 0));
  }
  const int n = ::poll(fds.data(), fds.size(), timeout_ms);
  if (n < 0) return errno == EINTR ? 0 : -1;
  for (std::size_t i = 0; i < entries.size(); ++i) {
    entries[i].readable = (fds[i].revents & POLLIN) != 0;
    entries[i].writable = (fds[i].revents & POLLOUT) != 0;
    entries[i].failed = (fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0;
  }
  return n;
}

Waker::Waker() {
  read_ = ::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
  write_ = read_;
}

Waker::~Waker() {
  if (read_ != kInvalid) ::close(fd(read_));
}

void Waker::notify() noexcept {
  const std::uint64_t one = 1;
  if (write_ != kInvalid) [[maybe_unused]]
    const auto n = ::write(fd(write_), &one, sizeof(one));
}

void Waker::drain() noexcept {
  std::uint64_t v = 0;
  if (read_ != kInvalid) [[maybe_unused]]
    const auto n = ::read(fd(read_), &v, sizeof(v));
}

std::vector<Interface> ipv4_interfaces() {
  std::vector<Interface> out;
  ifaddrs* all = nullptr;
  if (::getifaddrs(&all) != 0) return out;
  for (const ifaddrs* i = all; i != nullptr; i = i->ifa_next) {
    if (i->ifa_addr == nullptr || i->ifa_addr->sa_family != AF_INET) continue;
    if ((i->ifa_flags & IFF_LOOPBACK) != 0 || (i->ifa_flags & IFF_UP) == 0) continue;
    const auto* in = reinterpret_cast<const sockaddr_in*>(i->ifa_addr);
    if (std::string a = text_of(in->sin_addr); !a.empty())
      out.push_back({i->ifa_name != nullptr ? i->ifa_name : "", std::move(a)});
  }
  ::freeifaddrs(all);
  return out;
}

std::optional<std::string> address_toward(std::string_view peer_ipv4) {
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(9);
  if (!parse_ipv4(peer_ipv4, to.sin_addr)) return std::nullopt;
  Socket s(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!s.valid() || ::connect(fd(s.get()), reinterpret_cast<const sockaddr*>(&to), sizeof(to)) != 0)
    return std::nullopt;
  std::string me = local_address(s);
  if (me.empty()) return std::nullopt;
  return me;
}

}  // namespace huysync::backends::net
