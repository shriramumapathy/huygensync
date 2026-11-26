// UNTESTED: written on Linux, never compiled locally.
// net.hpp on Windows: Winsock 2, WSAPoll, and a loopback UDP socket for the Waker (WSAPoll waits only on
// sockets). Mirrors net_posix.cpp, which the Linux tests cover.
#include <mutex>

#include <iphlpapi.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#include "net.hpp"

namespace huysync::backends::net {
namespace {

SOCKET sock(Handle h) { return static_cast<SOCKET>(h); }
Handle handle_of(SOCKET s) { return s == INVALID_SOCKET ? kInvalid : static_cast<Handle>(s); }

bool set_nonblocking(SOCKET s) {
  u_long on = 1;
  return ::ioctlsocket(s, FIONBIO, &on) == 0;
}

Error io_error(const char* what) { return Error{ErrorCode::kIo, std::string(what) + ": " + last_error()}; }

bool parse_ipv4(std::string_view ipv4, in_addr& out) {
  const std::string s(ipv4);
  return ::inet_pton(AF_INET, s.c_str(), &out) == 1;
}

std::string text_of(const in_addr& a) {
  char buf[INET_ADDRSTRLEN] = {};
  return ::inet_ntop(AF_INET, &a, buf, sizeof(buf)) != nullptr ? std::string(buf) : std::string();
}

IoResult io_result(int n) {
  if (n > 0) return {Io::kOk, static_cast<std::size_t>(n)};
  if (n == 0) return {Io::kClosed, 0};
  const int e = ::WSAGetLastError();
  if (e == WSAEWOULDBLOCK || e == WSAEINTR) return {Io::kWouldBlock, 0};
  return {Io::kError, 0};
}

int len_of(std::size_t n) { return static_cast<int>(std::min<std::size_t>(n, 1u << 30)); }

}  // namespace

void Socket::reset(Handle h) noexcept {
  if (h_ != kInvalid) ::closesocket(sock(h_));
  h_ = h;
}

void startup() {
  static std::once_flag once;
  std::call_once(once, [] {
    WSADATA data;
    ::WSAStartup(MAKEWORD(2, 2), &data);
  });
}

std::string last_error() {
  const int e = ::WSAGetLastError();
  char* text = nullptr;
  ::FormatMessageA(
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
      static_cast<DWORD>(e), 0, reinterpret_cast<LPSTR>(&text), 0, nullptr);
  std::string out = text != nullptr ? text : "error " + std::to_string(e);
  ::LocalFree(text);
  while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
  return out;
}

Result<Socket> listen_tcp(std::string_view ipv4, std::uint16_t port, int backlog) {
  startup();
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (!parse_ipv4(ipv4, addr.sin_addr)) return Error{ErrorCode::kInvalidArgument, "not an IPv4 address"};
  Socket s(
      handle_of(::WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, nullptr, 0, WSA_FLAG_NO_HANDLE_INHERIT)));
  if (!s.valid()) return io_error("socket");
  // Windows' SO_REUSEADDR lets another program take the port; exclusive use is what Unix's means here.
  const BOOL on = TRUE;
  ::setsockopt(sock(s.get()), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&on),
               sizeof(on));
  if (::bind(sock(s.get()), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
    return io_error("bind");
  if (::listen(sock(s.get()), backlog) != 0) return io_error("listen");
  if (!set_nonblocking(sock(s.get()))) return io_error("non-blocking");
  return s;
}

std::uint16_t local_port(const Socket& s) {
  sockaddr_in addr{};
  int len = sizeof(addr);
  if (::getsockname(sock(s.get()), reinterpret_cast<sockaddr*>(&addr), &len) != 0) return 0;
  return ntohs(addr.sin_port);
}

std::string local_address(const Socket& s) {
  sockaddr_in addr{};
  int len = sizeof(addr);
  if (::getsockname(sock(s.get()), reinterpret_cast<sockaddr*>(&addr), &len) != 0) return {};
  return text_of(addr.sin_addr);
}

std::optional<Accepted> accept(const Socket& listener) {
  sockaddr_in peer{};
  int len = sizeof(peer);
  Socket s(handle_of(::accept(sock(listener.get()), reinterpret_cast<sockaddr*>(&peer), &len)));
  if (!s.valid() || !set_nonblocking(sock(s.get()))) return std::nullopt;
  ::SetHandleInformation(reinterpret_cast<HANDLE>(sock(s.get())), HANDLE_FLAG_INHERIT, 0);
  Accepted a;
  a.peer = text_of(peer.sin_addr);
  a.port = ntohs(peer.sin_port);
  a.socket = std::move(s);
  return a;
}

// Every address the name has (IPv4 and IPv6), in the order the resolver gives, until one answers.
Result<Socket> connect_tcp(std::string_view host, std::uint16_t port, int timeout_ms) {
  startup();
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
    Socket s(handle_of(
        ::WSASocketW(a->ai_family, a->ai_socktype, a->ai_protocol, nullptr, 0, WSA_FLAG_NO_HANDLE_INHERIT)));
    if (!s.valid() || !set_nonblocking(sock(s.get()))) continue;
    const int r = ::connect(sock(s.get()), a->ai_addr, static_cast<int>(a->ai_addrlen));
    if (r != 0 && ::WSAGetLastError() != WSAEWOULDBLOCK) {
      last = io_error("connect");
      continue;
    }
    if (r != 0) {
      WSAPOLLFD w{sock(s.get()), POLLWRNORM, 0};
      if (::WSAPoll(&w, 1, timeout_ms) <= 0) {
        last = Error{ErrorCode::kTimeout, "connecting to " + h + " timed out"};
        continue;
      }
      int err = 0;
      int len = sizeof(err);
      ::getsockopt(sock(s.get()), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
      if (err != 0 || (w.revents & (POLLERR | POLLHUP)) != 0) {
        last = Error{ErrorCode::kDisconnected, "connect failed (" + std::to_string(err) + ")"};
        continue;
      }
    }
    const BOOL one = TRUE;
    ::setsockopt(sock(s.get()), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof(one));
    ::freeaddrinfo(found);
    return s;
  }
  ::freeaddrinfo(found);
  return last;
}

IoResult send_some(Handle h, std::span<const char> data) {
  return io_result(::send(sock(h), data.data(), len_of(data.size()), 0));  // Windows has no SIGPIPE
}

IoResult recv_some(Handle h, std::span<char> into, bool peek) {
  return io_result(::recv(sock(h), into.data(), len_of(into.size()), peek ? MSG_PEEK : 0));
}

void shutdown_send(const Socket& s) { ::shutdown(sock(s.get()), SD_SEND); }

Result<Socket> udp_socket(std::string_view ipv4, std::uint16_t port, bool reuse) {
  startup();
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  if (!parse_ipv4(ipv4, addr.sin_addr)) return Error{ErrorCode::kInvalidArgument, "not an IPv4 address"};
  Socket s(handle_of(::WSASocketW(AF_INET, SOCK_DGRAM, IPPROTO_UDP, nullptr, 0, WSA_FLAG_NO_HANDLE_INHERIT)));
  if (!s.valid()) return io_error("socket");
  if (reuse) {  // here SO_REUSEADDR is what lets mDNS share 5353 with Windows' own responder
    const BOOL on = TRUE;
    ::setsockopt(sock(s.get()), SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&on), sizeof(on));
  }
  if (::bind(sock(s.get()), reinterpret_cast<const sockaddr*>(&addr), sizeof(addr)) != 0)
    return io_error("bind");
  if (!set_nonblocking(sock(s.get()))) return io_error("non-blocking");
  return s;
}

Status join_multicast(const Socket& s, std::string_view group, std::string_view interface_ipv4, int ttl) {
  ip_mreq m{};
  if (!parse_ipv4(group, m.imr_multiaddr) || !parse_ipv4(interface_ipv4, m.imr_interface))
    return Error{ErrorCode::kInvalidArgument, "not an IPv4 address"};
  if (::setsockopt(sock(s.get()), IPPROTO_IP, IP_ADD_MEMBERSHIP, reinterpret_cast<const char*>(&m),
                   sizeof(m)) != 0)
    return io_error("join group");
  const DWORD t = static_cast<DWORD>(ttl);
  ::setsockopt(sock(s.get()), IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<const char*>(&t), sizeof(t));
  return ok_status();
}

void set_multicast_ttl(const Socket& s, int ttl) {
  const DWORD t = static_cast<DWORD>(ttl);
  ::setsockopt(sock(s.get()), IPPROTO_IP, IP_MULTICAST_TTL, reinterpret_cast<const char*>(&t), sizeof(t));
}

IoResult send_to(const Socket& s, std::span<const char> data, std::string_view ipv4, std::uint16_t port) {
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(port);
  if (!parse_ipv4(ipv4, to.sin_addr)) return {Io::kError, 0};
  return io_result(::sendto(sock(s.get()), data.data(), len_of(data.size()), 0,
                            reinterpret_cast<const sockaddr*>(&to), sizeof(to)));
}

IoResult recv_from(const Socket& s, std::span<char> into, From& from) {
  sockaddr_in peer{};
  int len = sizeof(peer);
  const int n = ::recvfrom(sock(s.get()), into.data(), len_of(into.size()), 0,
                           reinterpret_cast<sockaddr*>(&peer), &len);
  if (n >= 0) {
    from.address = text_of(peer.sin_addr);
    from.port = ntohs(peer.sin_port);
    return {Io::kOk, static_cast<std::size_t>(n)};
  }
  return io_result(n);
}

int poll(std::span<PollEntry> entries, int timeout_ms) {
  std::vector<WSAPOLLFD> fds(entries.size());
  for (std::size_t i = 0; i < entries.size(); ++i) {
    fds[i].fd = sock(entries[i].handle);
    fds[i].events = static_cast<SHORT>((entries[i].want_read ? POLLRDNORM : 0) |
                                       (entries[i].want_write ? POLLWRNORM : 0));
  }
  if (fds.empty()) {  // WSAPoll refuses an empty set: wait as poll(2) would
    ::Sleep(timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms));
    return 0;
  }
  const int n = ::WSAPoll(fds.data(), static_cast<ULONG>(fds.size()), timeout_ms);
  if (n == SOCKET_ERROR) return -1;
  for (std::size_t i = 0; i < entries.size(); ++i) {
    entries[i].readable = (fds[i].revents & (POLLRDNORM | POLLHUP)) != 0;
    entries[i].writable = (fds[i].revents & POLLWRNORM) != 0;
    entries[i].failed = (fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) != 0;
  }
  return n;
}

// A UDP socket bound to a free loopback port, connected to itself: notify() sends a byte to it, poll sees
// it readable, drain() reads every byte.
Waker::Waker() {
  startup();
  auto s = udp_socket("127.0.0.1", 0, false);
  if (!s) return;
  sockaddr_in self{};
  self.sin_family = AF_INET;
  self.sin_port = htons(local_port(*s));
  self.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::connect(sock(s->get()), reinterpret_cast<const sockaddr*>(&self), sizeof(self)) != 0) return;
  read_ = s->release();
  write_ = read_;
}

Waker::~Waker() {
  if (read_ != kInvalid) ::closesocket(sock(read_));
}

void Waker::notify() noexcept {
  const char one = 1;
  if (write_ != kInvalid) ::send(sock(write_), &one, 1, 0);
}

void Waker::drain() noexcept {
  char buf[64];
  if (read_ == kInvalid) return;
  while (::recv(sock(read_), buf, sizeof(buf), 0) > 0) {
  }
}

std::vector<Interface> ipv4_interfaces() {
  std::vector<Interface> out;
  ULONG size = 16 * 1024;
  std::vector<unsigned char> buf(size);
  auto* list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
  const ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
  if (::GetAdaptersAddresses(AF_INET, flags, nullptr, list, &size) == ERROR_BUFFER_OVERFLOW) {
    buf.resize(size);
    list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data());
  }
  if (::GetAdaptersAddresses(AF_INET, flags, nullptr, list, &size) != NO_ERROR) return out;
  for (auto* a = list; a != nullptr; a = a->Next) {
    if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
    for (auto* u = a->FirstUnicastAddress; u != nullptr; u = u->Next) {
      const auto* in = reinterpret_cast<const sockaddr_in*>(u->Address.lpSockaddr);
      if (std::string s = text_of(in->sin_addr); !s.empty()) {
        // The friendly name ("Wi-Fi", "vEthernet (WSL)") as UTF-8.
        char name[256] = {};
        ::WideCharToMultiByte(CP_UTF8, 0, a->FriendlyName, -1, name, sizeof(name), nullptr, nullptr);
        out.push_back({name, std::move(s)});
      }
    }
  }
  return out;
}

std::optional<std::string> address_toward(std::string_view peer_ipv4) {
  startup();
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(9);
  if (!parse_ipv4(peer_ipv4, to.sin_addr)) return std::nullopt;
  Socket s(handle_of(::WSASocketW(AF_INET, SOCK_DGRAM, IPPROTO_UDP, nullptr, 0, WSA_FLAG_NO_HANDLE_INHERIT)));
  if (!s.valid() || ::connect(sock(s.get()), reinterpret_cast<const sockaddr*>(&to), sizeof(to)) != 0)
    return std::nullopt;
  std::string me = local_address(s);
  if (me.empty()) return std::nullopt;
  return me;
}

}  // namespace huysync::backends::net
