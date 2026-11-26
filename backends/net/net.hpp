// Sockets for every network backend (the web server, TLS, the media server, MQTT, DLNA, Cast), the same on
// Linux and Windows: net_posix.cpp is built on Unix, net_win.cpp (Winsock) on Windows. What lies above
// (HTTP, WebSocket, TLS records, MQTT packets, SSDP, CASTV2) never sees which.
//
// Everything is non-blocking except connect_tcp, which waits at most its timeout. A Socket closes itself.
// A Waker is something poll() can wait on that another thread can set: how a thread blocked in poll() is
// told to look at its queue or stop.
//
// Thread-safety: a Socket is used by one thread at a time; Waker::notify may be called from any thread.
// Not real-time safe (system calls). Errors are returned, never thrown.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/util/result.hpp"

namespace huysync::backends::net {

// A socket's handle: an int on Unix, a SOCKET (an unsigned pointer-sized number) on Windows.
using Handle = std::intptr_t;
inline constexpr Handle kInvalid = -1;

class Socket {
 public:
  Socket() = default;
  explicit Socket(Handle h) noexcept : h_(h) {}
  Socket(Socket&& o) noexcept : h_(o.release()) {}
  Socket& operator=(Socket&& o) noexcept {
    if (this != &o) reset(o.release());
    return *this;
  }
  Socket(const Socket&) = delete;
  Socket& operator=(const Socket&) = delete;
  ~Socket() { reset(); }

  [[nodiscard]] Handle get() const noexcept { return h_; }
  [[nodiscard]] bool valid() const noexcept { return h_ != kInvalid; }
  void reset(Handle h = kInvalid) noexcept;
  Handle release() noexcept {
    const Handle h = h_;
    h_ = kInvalid;
    return h;
  }

 private:
  Handle h_ = kInvalid;
};

// Winsock wants WSAStartup before the first call; every function here calls this itself. A no-op on Unix.
void startup();

// What the last call that failed said, in words.
std::string last_error();

// --- TCP ---------------------------------------------------------------------------------------------

// Listening on an IPv4 address ("127.0.0.1", "0.0.0.0") and port (0: any free one), non-blocking.
Result<Socket> listen_tcp(std::string_view ipv4, std::uint16_t port, int backlog = 16);
// The port a socket is bound to (what listen_tcp(…, 0) was given).
std::uint16_t local_port(const Socket& s);
// The local IPv4 address a connected socket uses (the address a peer reaches us on).
std::string local_address(const Socket& s);

struct Accepted {
  Socket socket;     // non-blocking
  std::string peer;  // the peer's IPv4 address
  std::uint16_t port = 0;
};
// The next waiting connection, or nothing when none waits (or on an error, which the next poll shows).
std::optional<Accepted> accept(const Socket& listener);

// Connects to a host name or address, waiting at most `timeout_ms`; the socket is then non-blocking.
Result<Socket> connect_tcp(std::string_view host, std::uint16_t port, int timeout_ms);

enum class Io : std::uint8_t { kOk, kWouldBlock, kClosed, kError };
struct IoResult {
  Io state = Io::kError;
  std::size_t n = 0;  // bytes moved when kOk
};
// As much as the socket takes now. Never raises SIGPIPE.
IoResult send_some(Handle h, std::span<const char> data);
// As much as is there now; `peek` leaves it there.
IoResult recv_some(Handle h, std::span<char> into, bool peek = false);
inline IoResult send_some(const Socket& s, std::span<const char> data) { return send_some(s.get(), data); }
inline IoResult recv_some(const Socket& s, std::span<char> into, bool peek = false) {
  return recv_some(s.get(), into, peek);
}
// Stops sending (the peer reads the end of the stream).
void shutdown_send(const Socket& s);

// --- UDP (SSDP, mDNS) ------------------------------------------------------------------------------------

// A UDP socket bound to `ipv4`:`port` (port 0: any), non-blocking; `reuse` lets other programs bind the
// same port (mDNS's 5353).
Result<Socket> udp_socket(std::string_view ipv4, std::uint16_t port, bool reuse);
// Joins a multicast group on the interface with address `interface_ipv4` ("0.0.0.0": the default one), and
// sets the TTL of what is sent to the group.
Status join_multicast(const Socket& s, std::string_view group, std::string_view interface_ipv4, int ttl);
// How far what is sent to a multicast group may travel (routers it may cross), without joining it.
void set_multicast_ttl(const Socket& s, int ttl);
IoResult send_to(const Socket& s, std::span<const char> data, std::string_view ipv4, std::uint16_t port);
struct From {
  std::string address;
  std::uint16_t port = 0;
};
IoResult recv_from(const Socket& s, std::span<char> into, From& from);

// --- Waiting -----------------------------------------------------------------------------------------

struct PollEntry {
  Handle handle = kInvalid;
  bool want_read = false;
  bool want_write = false;
  // Filled in by poll():
  bool readable = false;
  bool writable = false;
  bool failed = false;  // hung up or in error
};
// Waits until one entry is ready or `timeout_ms` passes (-1: no limit). Returns how many are ready, 0 on
// timeout, -1 on an error (an interrupted wait counts as a timeout).
int poll(std::span<PollEntry> entries, int timeout_ms);

// Something poll() can wait on that any thread can set. An eventfd on Linux; a loopback UDP socket on
// Windows, whose poll can only wait on sockets.
class Waker {
 public:
  Waker();
  ~Waker();
  Waker(const Waker&) = delete;
  Waker& operator=(const Waker&) = delete;

  [[nodiscard]] bool valid() const noexcept { return read_ != kInvalid; }
  // What to put in a PollEntry with want_read.
  [[nodiscard]] Handle handle() const noexcept { return read_; }
  void notify() noexcept;
  // Takes every notification since the last drain (after poll said it is readable).
  void drain() noexcept;

 private:
  Handle read_ = kInvalid;
  Handle write_ = kInvalid;  // Windows: the socket the notification is sent from; Linux: the same eventfd
};

// --- The machine ------------------------------------------------------------------------------------

struct Interface {
  std::string name;     // "wlp2s0", "docker0"; on Windows the adapter's friendly name ("Wi-Fi")
  std::string address;  // its IPv4 address
};
// This machine's IPv4 interfaces that are up, loopback left out: where a phone could reach it.
std::vector<Interface> ipv4_interfaces();

// The address this machine uses to reach `peer_ipv4` (no packet is sent: a UDP socket only picks its
// route), or nothing when there is no route.
std::optional<std::string> address_toward(std::string_view peer_ipv4);

// "192.168.1.20" as a number (host order), or nothing when it is not a dotted IPv4 address.
std::optional<std::uint32_t> ipv4_value(std::string_view text);

}  // namespace huysync::backends::net
