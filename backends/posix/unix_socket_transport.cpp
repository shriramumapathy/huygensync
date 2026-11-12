#include "unix_socket_transport.hpp"

#include <cerrno>
#include <cstring>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "huysync/api/protocol.hpp"

namespace huysync::backends::posix {
namespace {

Result<sockaddr_un> make_addr(const std::string& path) {
  sockaddr_un addr{};
  addr.sun_family = AF_UNIX;
  if (path.empty() || path.size() >= sizeof(addr.sun_path)) {
    return Error{ErrorCode::kInvalidArgument, "socket path is empty or too long"};
  }
  std::memcpy(addr.sun_path, path.c_str(), path.size() + 1);
  return addr;
}

Error errno_error(const char* what) {
  return Error{ErrorCode::kIo, std::string(what) + ": " + std::strerror(errno)};
}

}  // namespace

UnixSocketTransport::UnixSocketTransport(UnixSocketConfig config) : config_(std::move(config)) {}

UnixSocketTransport::~UnixSocketTransport() { stop(); }

Status UnixSocketTransport::start(api::TransportSink& sink) {
  auto addr = make_addr(config_.path);
  if (!addr) return addr.error();
  sink_ = &sink;
  // A stale socket from a crashed daemon is removed; a live one means another daemon is running.
  struct stat info{};
  if (::lstat(config_.path.c_str(), &info) == 0) {
    if (!S_ISSOCK(info.st_mode))
      return Error{ErrorCode::kAlreadyExists, "socket path exists and is not a socket"};
    UniqueFd probe(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (::connect(probe.get(), reinterpret_cast<const sockaddr*>(&*addr), sizeof(*addr)) == 0) {
      return Error{ErrorCode::kAlreadyExists, "another daemon is listening on this socket"};
    }
    ::unlink(config_.path.c_str());
  }
  listen_fd_.reset(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  if (!listen_fd_.valid()) return errno_error("socket");
  // Owner-only from the start: fchmod on the unbound socket sets the mode bind() gives the file.
  ::fchmod(listen_fd_.get(), S_IRUSR | S_IWUSR);
  if (::bind(listen_fd_.get(), reinterpret_cast<const sockaddr*>(&*addr), sizeof(*addr)) != 0) {
    return errno_error("bind");
  }
  if (::chmod(config_.path.c_str(), S_IRUSR | S_IWUSR) != 0) return errno_error("chmod");
  if (::listen(listen_fd_.get(), 16) != 0) return errno_error("listen");
  wake_fd_.reset(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
  if (!wake_fd_.valid()) return errno_error("eventfd");
  thread_ = std::jthread([this](const std::stop_token& st) { loop(st); });
  return ok_status();
}

void UnixSocketTransport::stop() {
  if (thread_.joinable()) {
    thread_.request_stop();
    wake();
    thread_.join();
  }
  std::vector<api::ClientId> ids;
  {
    const std::lock_guard lock(mutex_);
    for (auto& [id, c] : conns_) ids.push_back(id);
    conns_.clear();
  }
  if (sink_) {
    for (auto id : ids) sink_->on_close(id);
  }
  if (listen_fd_.valid()) {
    listen_fd_.reset();
    ::unlink(config_.path.c_str());
  }
}

void UnixSocketTransport::wake() const noexcept {
  if (wake_fd_.valid()) {
    const std::uint64_t one = 1;
    [[maybe_unused]] const auto n = ::write(wake_fd_.get(), &one, sizeof(one));
  }
}

bool UnixSocketTransport::send(api::ClientId client, std::string message) {
  {
    const std::lock_guard lock(mutex_);
    const auto it = conns_.find(client);
    if (it == conns_.end() || it->second.closing) return false;
    Conn& c = it->second;
    message.push_back('\n');
    c.out_bytes += message.size();
    c.out.push_back(std::move(message));
    if (c.out_bytes > config_.max_queue_bytes) c.closing = true;  // a client that does not read is dropped
  }
  wake();
  return true;
}

void UnixSocketTransport::close(api::ClientId client) {
  {
    const std::lock_guard lock(mutex_);
    const auto it = conns_.find(client);
    if (it == conns_.end()) return;
    it->second.closing = true;
  }
  wake();
}

void UnixSocketTransport::accept_one() {
  UniqueFd fd(::accept4(listen_fd_.get(), nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
  if (!fd.valid()) return;
  ucred cred{};
  socklen_t len = sizeof(cred);
  if (::getsockopt(fd.get(), SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != ::getuid()) {
    return;  // another user: refuse silently
  }
  api::ClientId id = 0;
  {
    const std::lock_guard lock(mutex_);
    id = next_id_++;
    conns_[id].fd = std::move(fd);
  }
  sink_->on_open(id);
}

bool UnixSocketTransport::read_from(api::ClientId id, Conn& c) {
  char buf[4096];
  for (;;) {
    const ssize_t n = ::recv(c.fd.get(), buf, sizeof(buf), 0);
    if (n == 0) return false;
    if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
    c.in.append(buf, static_cast<std::size_t>(n));
    std::size_t start = 0;
    for (;;) {
      const auto nl = c.in.find('\n', start);
      if (nl == std::string::npos) break;
      std::string msg = c.in.substr(start, nl - start);
      start = nl + 1;
      if (!msg.empty()) sink_->on_message(id, std::move(msg));
    }
    c.in.erase(0, start);
    if (c.in.size() > api::kMaxMessageBytes) return false;  // no newline within the limit: drop the client
  }
}

bool UnixSocketTransport::write_to(Conn& c) {
  while (!c.out.empty()) {
    const std::string& front = c.out.front();
    const ssize_t n =
        ::send(c.fd.get(), front.data() + c.out_offset, front.size() - c.out_offset, MSG_NOSIGNAL);
    if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
    c.out_offset += static_cast<std::size_t>(n);
    if (c.out_offset == front.size()) {
      c.out_bytes -= front.size();
      c.out.pop_front();
      c.out_offset = 0;
    }
  }
  return true;
}

void UnixSocketTransport::loop(const std::stop_token& st) {
  std::vector<pollfd> fds;
  std::vector<api::ClientId> ids;
  int drain_rounds = 0;
  for (;;) {
    if (st.stop_requested()) {
      // Flush replies already queued (the answer to "shutdown", say) before closing; bounded.
      bool pending = false;
      {
        const std::lock_guard lock(mutex_);
        for (const auto& [id, c] : conns_) pending = pending || !c.out.empty();
      }
      if (!pending || ++drain_rounds > 20) break;
    }
    fds.clear();
    ids.clear();
    fds.push_back(pollfd{listen_fd_.get(), POLLIN, 0});
    fds.push_back(pollfd{wake_fd_.get(), POLLIN, 0});
    {
      const std::lock_guard lock(mutex_);
      for (auto& [id, c] : conns_) {
        short ev = POLLIN;
        if (!c.out.empty()) ev = static_cast<short>(ev | POLLOUT);
        fds.push_back(pollfd{c.fd.get(), ev, 0});
        ids.push_back(id);
      }
    }
    if (::poll(fds.data(), fds.size(), st.stop_requested() ? 50 : -1) < 0 && errno != EINTR) break;
    if ((fds[1].revents & POLLIN) != 0) {
      std::uint64_t v = 0;
      [[maybe_unused]] const auto n = ::read(wake_fd_.get(), &v, sizeof(v));
    }
    if ((fds[0].revents & POLLIN) != 0 && !st.stop_requested()) accept_one();
    std::vector<api::ClientId> dead;
    for (std::size_t i = 0; i < ids.size(); ++i) {
      const auto rev = fds[i + 2].revents;
      const std::lock_guard lock(mutex_);
      auto it = conns_.find(ids[i]);
      if (it == conns_.end()) continue;
      Conn& c = it->second;
      bool alive = !c.closing || !c.out.empty();
      if (alive && (rev & (POLLERR | POLLHUP | POLLNVAL)) != 0 && (rev & POLLIN) == 0) alive = false;
      if (alive && (rev & POLLIN) != 0) {
        // The sink only queues work; it never calls back into this transport synchronously.
        alive = read_from(ids[i], c);
      }
      if (alive && (rev & POLLOUT) != 0) alive = write_to(c);
      if (c.closing && c.out.empty()) alive = false;
      if (c.closing && c.out_bytes > config_.max_queue_bytes) alive = false;
      if (!alive) dead.push_back(ids[i]);
    }
    for (auto id : dead) {
      {
        const std::lock_guard lock(mutex_);
        conns_.erase(id);
      }
      sink_->on_close(id);
    }
  }
}

Result<UnixSocketClient> UnixSocketClient::connect(const std::string& path) {
  auto addr = make_addr(path);
  if (!addr) return addr.error();
  UniqueFd fd(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd.valid()) return errno_error("socket");
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&*addr), sizeof(*addr)) != 0) {
    return Error{ErrorCode::kUnavailable, "cannot connect to " + path + ": " + std::strerror(errno)};
  }
  return UnixSocketClient(std::move(fd));
}

Status UnixSocketClient::send(const std::string& message) {
  std::string line = message + "\n";
  std::size_t off = 0;
  while (off < line.size()) {
    const ssize_t n = ::send(fd_.get(), line.data() + off, line.size() - off, MSG_NOSIGNAL);
    if (n < 0) {
      if (errno == EINTR) continue;
      return errno_error("send");
    }
    off += static_cast<std::size_t>(n);
  }
  return ok_status();
}

Result<std::string> UnixSocketClient::receive(Duration timeout) {
  for (;;) {
    if (const auto nl = buffer_.find('\n'); nl != std::string::npos) {
      std::string msg = buffer_.substr(0, nl);
      buffer_.erase(0, nl + 1);
      return msg;
    }
    pollfd p{fd_.get(), POLLIN, 0};
    const int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count());
    const int r = ::poll(&p, 1, ms);
    if (r == 0) return Error{ErrorCode::kTimeout, "no reply from the daemon"};
    if (r < 0) {
      if (errno == EINTR) continue;
      return errno_error("poll");
    }
    char buf[4096];
    const ssize_t n = ::recv(fd_.get(), buf, sizeof(buf), 0);
    if (n == 0) return Error{ErrorCode::kDisconnected, "the daemon closed the connection"};
    if (n < 0) {
      if (errno == EINTR) continue;
      return errno_error("recv");
    }
    buffer_.append(buf, static_cast<std::size_t>(n));
    if (buffer_.size() > api::kMaxMessageBytes) return Error{ErrorCode::kOutOfRange, "reply too large"};
  }
}

}  // namespace huysync::backends::posix
