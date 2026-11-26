#include "media_server.hpp"

#include <array>
#include <atomic>
#include <cerrno>
#include <filesystem>
#include <list>
#include <mutex>
#include <random>
#include <stop_token>
#include <thread>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include "http_parse.hpp"
#include "media_logic.hpp"
#include "posix/unique_fd.hpp"

namespace huysync::webui {
namespace {

using backends::posix::UniqueFd;

constexpr int kMaxConnections = 8;
constexpr int kIoTimeoutMs = 10'000;
constexpr std::size_t kChunk = 256 * 1024;

std::string new_token() {
  std::array<unsigned char, 32> b{};
  std::size_t got = 0;
  while (got < b.size()) {
    const ssize_t n = ::getrandom(b.data() + got, b.size() - got, 0);
    if (n > 0) {
      got += static_cast<std::size_t>(n);
    } else if (errno != EINTR) {
      std::random_device rd;  // a kernel without getrandom(2)
      for (; got < b.size(); ++got) b[got] = static_cast<unsigned char>(rd());
    }
  }
  static constexpr char kHex[] = "0123456789abcdef";
  std::string s;
  for (unsigned char c : b) {
    s.push_back(kHex[c >> 4]);
    s.push_back(kHex[c & 15]);
  }
  return s;
}

bool same(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  unsigned char d = 0;
  for (std::size_t i = 0; i < a.size(); ++i) d |= static_cast<unsigned char>(a[i] ^ b[i]);
  return d == 0;
}

Result<UniqueFd> listen_at(const in_addr& addr, std::uint16_t& port) {
  UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd.valid()) return Error{ErrorCode::kIo, "media server: socket"};
  const int one = 1;
  ::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr = addr;
  a.sin_port = 0;
  if (::bind(fd.get(), reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0 || ::listen(fd.get(), 16) != 0)
    return Error{ErrorCode::kIo, "media server: cannot listen"};
  socklen_t len = sizeof(a);
  ::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&a), &len);
  port = ntohs(a.sin_port);
  return fd;
}

// The address this computer reaches `peer` from (no packet is sent: a UDP socket only picks its route).
std::optional<in_addr> route_to(const std::string& peer) {
  in_addr p{};
  if (::inet_pton(AF_INET, peer.c_str(), &p) != 1) return std::nullopt;
  UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd.valid()) return std::nullopt;
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr = p;
  a.sin_port = htons(9);
  if (::connect(fd.get(), reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) return std::nullopt;
  sockaddr_in me{};
  socklen_t len = sizeof(me);
  if (::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&me), &len) != 0) return std::nullopt;
  return me.sin_addr;
}

std::string dotted(const in_addr& a) {
  char buf[INET_ADDRSTRLEN] = {};
  ::inet_ntop(AF_INET, &a, buf, sizeof(buf));
  return buf;
}

bool wait_for(int fd, short events, const std::stop_token& stop) {
  for (int waited = 0; waited < kIoTimeoutMs && !stop.stop_requested(); waited += 250) {
    pollfd p{fd, events, 0};
    const int r = ::poll(&p, 1, 250);
    if (r > 0) return (p.revents & (POLLERR | POLLHUP | POLLNVAL)) == 0 || (p.revents & events) != 0;
    if (r < 0 && errno != EINTR) return false;
  }
  return false;
}

bool send_all(int fd, const char* data, std::size_t n, const std::stop_token& stop) {
  while (n > 0) {
    if (!wait_for(fd, POLLOUT, stop)) return false;
    const ssize_t w = ::send(fd, data, n, MSG_NOSIGNAL);
    if (w < 0 && (errno == EINTR || errno == EAGAIN)) continue;
    if (w <= 0) return false;
    data += w;
    n -= static_cast<std::size_t>(w);
  }
  return true;
}

void reply_plain(int fd, int status, const char* text, const std::stop_token& stop) {
  const std::string body = std::string(text) + "\n";
  const std::string head = "HTTP/1.1 " + std::to_string(status) + " " + text +
                           "\r\nContent-Type: text/plain\r\nContent-Length: " + std::to_string(body.size()) +
                           "\r\nConnection: close\r\n\r\n" + body;
  (void)send_all(fd, head.data(), head.size(), stop);
}

class HttpMediaServer final : public api::MediaServer {
 public:
  Status start() {
    in_addr lo{};
    lo.s_addr = htonl(INADDR_LOOPBACK);
    auto fd = listen_at(lo, local_port_);
    if (!fd) return fd.error();
    local_ = std::move(*fd);
    wake_ = UniqueFd(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
    if (!wake_.valid()) return Error{ErrorCode::kIo, "media server: eventfd"};
    accepter_ = std::jthread([this](const std::stop_token& st) { accept_loop(st); });
    return ok_status();
  }
  ~HttpMediaServer() override {
    accepter_.request_stop();
    wake();
    if (accepter_.joinable()) accepter_.join();
    std::list<Worker> workers;
    {
      const std::lock_guard l(mutex_);
      workers.swap(workers_);
    }
    for (auto& w : workers) w.thread.request_stop();
    workers.clear();  // joins each, outside the lock they take
  }

  Result<Link> publish(const std::string& path) override {
    std::error_code ec;
    const auto real = std::filesystem::canonical(path, ec);  // links resolved once, here
    if (ec || !std::filesystem::is_regular_file(real, ec)) return Error{ErrorCode::kNotFound, "no such file"};
    const std::lock_guard l(mutex_);
    path_ = real.string();
    token_ = new_token();
    ++generation_;
    close_lan_locked();
    return link_locked();
  }

  Result<Link> share_with(const std::string& peer) override {
    const std::lock_guard l(mutex_);
    if (token_.empty()) return Error{ErrorCode::kNotFound, "no video is published"};
    const auto me = route_to(peer);
    if (!me) return Error{ErrorCode::kUnavailable, "this computer has no route to " + peer};
    if (!lan_.valid() || lan_addr_.s_addr != me->s_addr) {
      close_lan_locked();
      auto fd = listen_at(*me, lan_port_);
      if (!fd) return fd.error();
      lan_ = std::move(*fd);
      lan_addr_ = *me;
    }
    peer_ = peer;
    wake();
    return link_locked();
  }

  [[nodiscard]] std::string local_origin() const override {
    return "http://127.0.0.1:" + std::to_string(local_port_);
  }

  void withdraw() override {
    const std::lock_guard l(mutex_);
    token_.clear();
    path_.clear();
    ++generation_;
    close_lan_locked();
  }

 private:
  struct Worker {
    std::jthread thread;
    std::shared_ptr<std::atomic<bool>> done;
  };

  [[nodiscard]] Link link_locked() const {
    Link k;
    k.local_url = "http://127.0.0.1:" + std::to_string(local_port_) + "/media/" + token_;
    if (lan_.valid())
      k.lan_url = "http://" + dotted(lan_addr_) + ":" + std::to_string(lan_port_) + "/media/" + token_;
    return k;
  }
  void close_lan_locked() {
    if (lan_.valid()) retired_.push_back(std::move(lan_));  // closed by the accepting thread, which polls it
    lan_ = UniqueFd();
    peer_.clear();
    wake();
  }
  void wake() const noexcept {
    const std::uint64_t one = 1;
    if (wake_.valid()) [[maybe_unused]]
      const auto n = ::write(wake_.get(), &one, sizeof(one));
  }

  void accept_loop(const std::stop_token& stop) {
    while (!stop.stop_requested()) {
      std::array<pollfd, 3> p{};
      int lan_fd = -1;
      {
        const std::lock_guard l(mutex_);
        retired_.clear();
        lan_fd = lan_.valid() ? lan_.get() : -1;
        // Finished connections are joined here.
        workers_.remove_if([](Worker& w) { return w.done->load(); });
      }
      p[0] = {local_.get(), POLLIN, 0};
      p[1] = {wake_.get(), POLLIN, 0};
      p[2] = {lan_fd, POLLIN, 0};
      if (::poll(p.data(), lan_fd >= 0 ? 3 : 2, 1000) <= 0) continue;
      if ((p[1].revents & POLLIN) != 0) {
        std::uint64_t v = 0;
        [[maybe_unused]] const auto n = ::read(wake_.get(), &v, sizeof(v));
      }
      if ((p[0].revents & POLLIN) != 0) accept_one(local_.get(), false);
      if (lan_fd >= 0 && (p[2].revents & POLLIN) != 0) accept_one(lan_fd, true);
    }
  }

  void accept_one(int listen_fd, bool lan) {
    sockaddr_in from{};
    socklen_t len = sizeof(from);
    UniqueFd c(::accept4(listen_fd, reinterpret_cast<sockaddr*>(&from), &len, SOCK_CLOEXEC | SOCK_NONBLOCK));
    if (!c.valid()) return;
    const std::lock_guard l(mutex_);
    // On the network, only the TV it was shared with; anyone else is closed at once.
    if (lan && dotted(from.sin_addr) != peer_) return;
    if (static_cast<int>(workers_.size()) >= kMaxConnections) {
      std::stop_source s;
      reply_plain(c.get(), 503, "Busy", s.get_token());
      return;
    }
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto fd = std::make_shared<UniqueFd>(std::move(c));
    workers_.push_back(Worker{std::jthread([this, fd, done](const std::stop_token& st) {
                                serve(fd->get(), st);
                                done->store(true);
                                wake();
                              }),
                              done});
  }

  void serve(int fd, const std::stop_token& stop) {
    std::string in;
    std::optional<HttpRequest> req;
    while (!req) {
      if (in.size() > kMaxHeadBytes || !wait_for(fd, POLLIN, stop)) return;
      char buf[4096];
      const ssize_t n = ::recv(fd, buf, sizeof(buf), 0);
      if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
      if (n <= 0) return;
      in.append(buf, static_cast<std::size_t>(n));
      auto parsed = parse_request_head(in);
      if (!parsed) return reply_plain(fd, 400, "Bad Request", stop);
      req = *parsed;
    }
    if (req->method != "GET" && req->method != "HEAD")
      return reply_plain(fd, 405, "Method Not Allowed", stop);
    std::string path;
    std::uint64_t generation = 0;
    {
      const std::lock_guard l(mutex_);
      constexpr std::string_view kPrefix = "/media/";
      if (token_.empty() || !req->path.starts_with(kPrefix) ||
          !same(req->path.substr(kPrefix.size()), token_))
        return reply_plain(fd, 404, "Not Found", stop);
      path = path_;
      generation = generation_;
    }
    UniqueFd file(::open(path.c_str(), O_RDONLY | O_CLOEXEC));
    struct stat st{};
    if (!file.valid() || ::fstat(file.get(), &st) != 0 || !S_ISREG(st.st_mode))
      return reply_plain(fd, 404, "Not Found", stop);
    const auto size = static_cast<std::uint64_t>(st.st_size);
    bool unsatisfiable = false;
    const auto range = parse_range(req->header("range"), size, unsatisfiable);
    if (unsatisfiable) {
      const std::string h = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" +
                            std::to_string(size) + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
      (void)send_all(fd, h.data(), h.size(), stop);
      return;
    }
    const std::string head = media_head(range ? 206 : 200, media_type(path), size, range);
    if (!send_all(fd, head.data(), head.size(), stop) || req->method == "HEAD") return;
    std::uint64_t pos = range ? range->first : 0;
    const std::uint64_t end = range ? range->last + 1 : size;
    std::vector<char> buf(kChunk);
    while (pos < end && !stop.stop_requested()) {
      {
        const std::lock_guard l(mutex_);
        if (generation != generation_) return;  // withdrawn, or another file published
      }
      const std::size_t want = static_cast<std::size_t>(std::min<std::uint64_t>(kChunk, end - pos));
      const ssize_t n = ::pread(file.get(), buf.data(), want, static_cast<off_t>(pos));
      if (n <= 0) return;
      if (!send_all(fd, buf.data(), static_cast<std::size_t>(n), stop)) return;
      pos += static_cast<std::uint64_t>(n);
    }
  }

  mutable std::mutex mutex_;
  std::string path_;
  std::string token_;
  std::uint64_t generation_ = 0;
  std::string peer_;
  UniqueFd local_;
  std::uint16_t local_port_ = 0;
  UniqueFd lan_;
  in_addr lan_addr_{};
  std::uint16_t lan_port_ = 0;
  std::vector<UniqueFd> retired_;
  UniqueFd wake_;
  std::list<Worker> workers_;
  std::jthread accepter_;  // last: stopped and joined first
};

}  // namespace

Result<std::unique_ptr<api::MediaServer>> make_media_server() {
  auto s = std::make_unique<HttpMediaServer>();
  if (auto st = s->start(); !st) return st.error();
  return std::unique_ptr<api::MediaServer>(std::move(s));
}

}  // namespace huysync::webui
