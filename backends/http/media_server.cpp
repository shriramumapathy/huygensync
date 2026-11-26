#include "media_server.hpp"

#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <list>
#include <mutex>
#include <random>
#include <stop_token>
#include <thread>

#include "http_parse.hpp"
#include "media_logic.hpp"
#include "net/net.hpp"

namespace huysync::webui {
namespace {

namespace net = backends::net;
using net::Socket;

constexpr int kMaxConnections = 8;
constexpr int kIoTimeoutMs = 10'000;
constexpr std::size_t kChunk = 256 * 1024;

// 256 bits from the system's source of randomness (std::random_device is the kernel's on Linux and the
// system's cryptographic generator on Windows).
std::string new_token() {
  std::random_device rd;
  static constexpr char kHex[] = "0123456789abcdef";
  std::string s;
  for (int i = 0; i < 8; ++i) {
    const std::uint32_t v = rd();
    for (int k = 0; k < 8; ++k) s.push_back(kHex[(v >> (4 * k)) & 15U]);
  }
  return s;
}

bool same(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  unsigned char d = 0;
  for (std::size_t i = 0; i < a.size(); ++i) d |= static_cast<unsigned char>(a[i] ^ b[i]);
  return d == 0;
}

Result<Socket> listen_at(const std::string& addr, std::uint16_t& port) {
  auto s = net::listen_tcp(addr, 0);
  if (!s) return Error{ErrorCode::kIo, "media server: cannot listen: " + s.error().message};
  port = net::local_port(*s);
  return s;
}

// Waits up to the I/O timeout for the socket to be ready, a quarter second at a time so a stop is seen.
bool wait_for(net::Handle fd, bool write, const std::stop_token& stop) {
  for (int waited = 0; waited < kIoTimeoutMs && !stop.stop_requested(); waited += 250) {
    std::array<net::PollEntry, 1> p{{{fd, !write, write}}};
    const int r = net::poll(p, 250);
    if (r > 0) return !p[0].failed || p[0].readable || p[0].writable;
    if (r < 0) return false;
  }
  return false;
}

bool send_all(net::Handle fd, const char* data, std::size_t n, const std::stop_token& stop) {
  while (n > 0) {
    if (!wait_for(fd, true, stop)) return false;
    const auto w = net::send_some(fd, {data, n});
    if (w.state == net::Io::kWouldBlock) continue;
    if (w.state != net::Io::kOk) return false;
    data += w.n;
    n -= w.n;
  }
  return true;
}

void reply_plain(net::Handle fd, int status, const char* text, const std::stop_token& stop) {
  const std::string body = std::string(text) + "\n";
  const std::string head = "HTTP/1.1 " + std::to_string(status) + " " + text +
                           "\r\nContent-Type: text/plain\r\nContent-Length: " + std::to_string(body.size()) +
                           "\r\nConnection: close\r\n\r\n" + body;
  (void)send_all(fd, head.data(), head.size(), stop);
}

class HttpMediaServer final : public api::MediaServer {
 public:
  Status start() {
    auto fd = listen_at("127.0.0.1", local_port_);
    if (!fd) return fd.error();
    local_ = std::move(*fd);
    if (!wake_.valid()) return Error{ErrorCode::kIo, "media server: cannot make a wake-up"};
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
    const auto me = net::address_toward(peer);
    if (!me) return Error{ErrorCode::kUnavailable, "this computer has no route to " + peer};
    if (!lan_.valid() || lan_addr_ != *me) {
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
      k.lan_url = "http://" + lan_addr_ + ":" + std::to_string(lan_port_) + "/media/" + token_;
    return k;
  }
  void close_lan_locked() {
    if (lan_.valid()) retired_.push_back(std::move(lan_));  // closed by the accepting thread, which polls it
    lan_ = Socket();
    peer_.clear();
    wake();
  }
  void wake() const noexcept { wake_.notify(); }

  void accept_loop(const std::stop_token& stop) {
    while (!stop.stop_requested()) {
      net::Handle lan_fd = net::kInvalid;
      {
        const std::lock_guard l(mutex_);
        retired_.clear();
        lan_fd = lan_.valid() ? lan_.get() : net::kInvalid;
        // Finished connections are joined here.
        workers_.remove_if([](Worker& w) { return w.done->load(); });
      }
      std::array<net::PollEntry, 3> p{
          {{local_.get(), true, false}, {wake_.handle(), true, false}, {lan_fd, true, false}}};
      const bool with_lan = lan_fd != net::kInvalid;
      if (net::poll(std::span(p.data(), with_lan ? 3 : 2), 1000) <= 0) continue;
      if (p[1].readable) wake_.drain();
      if (p[0].readable) accept_one(local_, false);
      if (with_lan && p[2].readable) accept_lan(lan_fd);
    }
  }

  // The network listener is found again under the lock (it may have been retired since the poll) and
  // accepted on there: accept does not block, and no pointer into the lists outlives the lock.
  void accept_lan(net::Handle fd) {
    std::optional<net::Accepted> c;
    {
      const std::lock_guard l(mutex_);
      if (lan_.valid() && lan_.get() == fd) c = net::accept(lan_);
      for (auto& r : retired_)
        if (r.get() == fd) c = net::accept(r);
    }
    take(std::move(c), true);
  }

  void accept_one(const Socket& listener, bool lan) { take(net::accept(listener), lan); }

  void take(std::optional<net::Accepted> c, bool lan) {
    if (!c) return;
    const std::lock_guard l(mutex_);
    // On the network, only the TV it was shared with; anyone else is closed at once.
    if (lan && c->peer != peer_) return;
    if (static_cast<int>(workers_.size()) >= kMaxConnections) {
      std::stop_source s;
      reply_plain(c->socket.get(), 503, "Busy", s.get_token());
      return;
    }
    auto done = std::make_shared<std::atomic<bool>>(false);
    auto fd = std::make_shared<Socket>(std::move(c->socket));
    workers_.push_back(Worker{std::jthread([this, fd, done](const std::stop_token& st) {
                                serve(fd->get(), st);
                                done->store(true);
                                wake();
                              }),
                              done});
  }

  void serve(net::Handle fd, const std::stop_token& stop) {
    std::string in;
    std::optional<HttpRequest> req;
    while (!req) {
      if (in.size() > kMaxHeadBytes || !wait_for(fd, false, stop)) return;
      char buf[4096];
      const auto r = net::recv_some(fd, buf);
      if (r.state == net::Io::kWouldBlock) continue;
      if (r.state != net::Io::kOk) return;
      in.append(buf, r.n);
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
    std::error_code ec;
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    const auto file_size = std::filesystem::file_size(path, ec);
    if (!file || ec || !std::filesystem::is_regular_file(path, ec))
      return reply_plain(fd, 404, "Not Found", stop);
    const auto size = static_cast<std::uint64_t>(file_size);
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
      file.seekg(static_cast<std::streamoff>(pos));
      file.read(buf.data(), static_cast<std::streamsize>(want));
      const auto n = static_cast<std::size_t>(file.gcount());
      if (n == 0) return;
      if (!send_all(fd, buf.data(), n, stop)) return;
      pos += n;
    }
  }

  mutable std::mutex mutex_;
  std::string path_;
  std::string token_;
  std::uint64_t generation_ = 0;
  std::string peer_;
  Socket local_;
  std::uint16_t local_port_ = 0;
  Socket lan_;
  std::string lan_addr_;
  std::uint16_t lan_port_ = 0;
  std::vector<Socket> retired_;
  mutable net::Waker wake_;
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
