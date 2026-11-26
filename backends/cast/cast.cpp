#include "cast.hpp"

#include <cerrno>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <thread>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include "huysync/api/protocol.hpp"

#include "cast_logic.hpp"
#include "posix/unique_fd.hpp"
#include "tls/tls.hpp"

namespace huysync::backends::cast {
namespace {

using api::Json;
constexpr const char* kSender = "sender-0";
constexpr const char* kReceiver = "receiver-0";
constexpr const char* kConnection = "urn:x-cast:com.google.cast.tp.connection";
constexpr const char* kHeartbeat = "urn:x-cast:com.google.cast.tp.heartbeat";
constexpr const char* kReceiverNs = "urn:x-cast:com.google.cast.receiver";
constexpr const char* kMedia = "urn:x-cast:com.google.cast.media";
constexpr const char* kDefaultReceiver = "CC1AD845";
constexpr auto kTimeout = std::chrono::milliseconds(5000);

// One TLS connection to a receiver: frames out, frames in, with deadlines from the daemon's clock.
class Link {
 public:
  Link(util::Clock& clock) : clock_(clock) {}
  Status open(const std::string& ip, int port) {
    auto client = tls::TlsClient::create();
    if (!client) return client.error();
    client_ = *client;
    fd_ = posix::UniqueFd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<std::uint16_t>(port));
    if (!fd_.valid() || ::inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1)
      return Error{ErrorCode::kInvalidArgument, "not an address: " + ip};
    if (::connect(fd_.get(), reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0 && errno != EINPROGRESS)
      return Error{ErrorCode::kUnavailable, "cannot reach the TV"};
    if (!wait(POLLOUT, clock_.now() + kTimeout)) return Error{ErrorCode::kTimeout, "the TV did not answer"};
    int err = 0;
    socklen_t len = sizeof(err);
    ::getsockopt(fd_.get(), SOL_SOCKET, SO_ERROR, &err, &len);
    if (err != 0) return Error{ErrorCode::kUnavailable, "cannot reach the TV"};
    auto s = client_->connect(fd_.get());
    if (!s) return s.error();
    tls_ = std::move(*s);
    return ok_status();
  }
  [[nodiscard]] int fd() const { return fd_.get(); }

  Status send(const std::string& dst, const char* ns, const Json& payload) {
    const std::string f = encode_frame(CastMessage{kSender, dst, ns, payload.dump()});
    std::size_t done = 0;
    const TimePoint end = clock_.now() + kTimeout;
    while (done < f.size()) {
      const long n = tls_->write(f.data() + done, f.size() - done);
      if (n > 0) {
        done += static_cast<std::size_t>(n);
        continue;
      }
      if (n == tls::TlsSession::kFail || !wait(tls_->wants_write() ? POLLOUT : POLLIN, end))
        return Error{ErrorCode::kIo, "the connection to the TV broke"};
    }
    return ok_status();
  }

  // The next message, waiting until `end`; nullopt on a timeout. An error when the connection broke.
  Result<std::optional<CastMessage>> next(TimePoint end) {
    for (;;) {
      if (in_.size() >= 4) {
        const std::uint32_t n = frame_length(in_);
        if (n > kMaxMessage) return Error{ErrorCode::kIo, "the TV sent too much"};
        if (in_.size() >= 4 + n) {
          auto m = decode_message(std::string_view(in_).substr(4, n));
          in_.erase(0, 4 + n);
          if (m) return std::optional<CastMessage>(std::move(*m));
          continue;  // binary or unknown: skip it
        }
      }
      char buf[8192];
      const long r = tls_->read(buf, sizeof(buf));
      if (r > 0) {
        in_.append(buf, static_cast<std::size_t>(r));
        continue;
      }
      if (r == 0 || r == tls::TlsSession::kFail) return Error{ErrorCode::kIo, "the TV closed the connection"};
      if (!wait(tls_->wants_write() ? POLLOUT : POLLIN, end)) return std::optional<CastMessage>{};
    }
  }

 private:
  bool wait(short ev, TimePoint end) {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(end - clock_.now()).count();
    if (ms <= 0) return false;
    pollfd p{fd_.get(), ev, 0};
    return ::poll(&p, 1, static_cast<int>(ms)) > 0;
  }
  util::Clock& clock_;
  std::shared_ptr<tls::TlsClient> client_;
  posix::UniqueFd fd_;
  std::unique_ptr<tls::TlsSession> tls_;
  std::string in_;
};

class CastTarget final : public api::VideoTarget {
 public:
  CastTarget(util::Clock& clock, std::string ip, int port)
      : clock_(clock),
        link_(clock),
        ip_(std::move(ip)),
        port_(port),
        wake_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}
  ~CastTarget() override {
    thread_.request_stop();
    signal();
  }

  Status start() {
    if (auto s = link_.open(ip_, port_); !s) return s;
    if (auto s = link_.send(kReceiver, kConnection, Json{{"type", "CONNECT"}}); !s) return s;
    thread_ = std::jthread([this](const std::stop_token& st) { run(st); });
    return ok_status();
  }

  void load(const std::string& url, const api::MediaInfo& info, double start_s, api::Done done) override {
    post([this, url, title = info.title, mime = mime_of(info), start_s, done = std::move(done)] {
      // The Default Media Receiver, muted (only the picture plays on the TV), then the video.
      auto app = request(kReceiver, kReceiverNs, Json{{"type", "LAUNCH"}, {"appId", kDefaultReceiver}},
                         "RECEIVER_STATUS", [](const Json& j) { return !transport_of(j).empty(); });
      if (!app) return done(app.error());
      transport_ = transport_of(*app);
      if (auto s = link_.send(transport_, kConnection, Json{{"type", "CONNECT"}}); !s) return done(s);
      (void)request(kReceiver, kReceiverNs, Json{{"type", "SET_VOLUME"}, {"volume", {{"muted", true}}}},
                    "RECEIVER_STATUS");
      Json media{{"contentId", url},
                 {"contentType", mime},
                 {"streamType", "BUFFERED"},
                 {"metadata", {{"metadataType", 0}, {"title", title}}}};
      auto st =
          request(transport_, kMedia,
                  Json{{"type", "LOAD"}, {"media", media}, {"autoplay", true}, {"currentTime", start_s}},
                  "MEDIA_STATUS", [](const Json& j) { return session_of(j) != 0; });
      if (!st) return done(st.error());
      media_session_ = session_of(*st);
      done(ok_status());
    });
  }
  void play(api::Done done) override { media_command(Json{{"type", "PLAY"}}, std::move(done)); }
  void pause(api::Done done) override { media_command(Json{{"type", "PAUSE"}}, std::move(done)); }
  void stop(api::Done done) override { media_command(Json{{"type", "STOP"}}, std::move(done)); }
  void seek(double s, api::Done done) override {
    media_command(Json{{"type", "SEEK"}, {"currentTime", s}, {"resumeState", "PLAYBACK_START"}},
                  std::move(done));
  }
  void position(std::function<void(Result<api::TvPosition>)> done) override {
    post([this, done = std::move(done)] {
      if (transport_.empty()) return done(Error{ErrorCode::kNotFound, "nothing is loaded on the TV"});
      const TimePoint t0 = clock_.now();
      auto st = request(transport_, kMedia, Json{{"type", "GET_STATUS"}}, "MEDIA_STATUS");
      const TimePoint t1 = clock_.now();
      if (!st) return done(st.error());
      const auto& list = (*st)["status"];
      if (!list.is_array() || list.empty()) return done(Error{ErrorCode::kNotFound, "the TV plays nothing"});
      api::TvPosition p;
      p.playing = list[0].value("playerState", "") == "PLAYING";
      p.media_s = list[0].value("currentTime", 0.0);
      p.resolution_s = 0.0;
      p.at = t0 + (t1 - t0) / 2;
      done(p);
    });
  }

 private:
  static std::string mime_of(const api::MediaInfo& info) {
    if (info.container.find("webm") != std::string::npos && info.video_codec != "h264") return "video/webm";
    if (info.container.find("matroska") != std::string::npos) return "video/x-matroska";
    return "video/mp4";
  }
  static std::string transport_of(const Json& j) {
    const auto& apps =
        j.contains("status") ? j["status"].value("applications", Json::array()) : Json::array();
    for (const auto& a : apps) {
      if (a.value("appId", "") == kDefaultReceiver) return a.value("transportId", "");
    }
    return "";
  }
  static std::int64_t session_of(const Json& j) {
    const auto& list = j.value("status", Json::array());
    return list.is_array() && !list.empty() ? list[0].value("mediaSessionId", std::int64_t{0}) : 0;
  }

  void media_command(Json cmd, api::Done done) {
    post([this, cmd = std::move(cmd), done = std::move(done)]() mutable {
      if (media_session_ == 0) return done(Error{ErrorCode::kNotFound, "nothing is loaded on the TV"});
      cmd["mediaSessionId"] = media_session_;
      auto r = request(transport_, kMedia, cmd, "MEDIA_STATUS");
      done(r ? ok_status() : Status(r.error()));
    });
  }

  // Sends a request and waits for the answer to it (its requestId, of type `want`, passing `accept`),
  // answering heartbeats meanwhile.
  Result<Json> request(const std::string& dst, const char* ns, Json body, const char* want,
                       const std::function<bool(const Json&)>& accept = {}) {
    const int id = ++request_id_;
    body["requestId"] = id;
    if (auto s = link_.send(dst, ns, body); !s) return s.error();
    const TimePoint end = clock_.now() + kTimeout;
    for (;;) {
      auto m = link_.next(end);
      if (!m) return m.error();
      if (!*m) return Error{ErrorCode::kTimeout, "the TV did not answer"};
      auto j = Json::parse((*m)->payload, nullptr, false);
      if (j.is_discarded() || !j.is_object()) continue;
      if (j.value("type", "") == "PING") {
        (void)link_.send((*m)->source, kHeartbeat, Json{{"type", "PONG"}});
        continue;
      }
      const std::string type = j.value("type", "");
      if (type == "LOAD_FAILED" || type == "INVALID_REQUEST" || type == "LAUNCH_ERROR")
        return Error{ErrorCode::kUnavailable,
                     "the TV said " + type + (j.contains("reason") ? ": " + j.value("reason", "") : "")};
      if (type == want && (j.value("requestId", 0) == id || (accept && accept(j)))) {
        if (!accept || accept(j)) return j;
      }
    }
  }

  void post(std::function<void()> f) {
    {
      const std::lock_guard l(mutex_);
      queue_.push_back(std::move(f));
    }
    signal();
  }
  void signal() const {
    const std::uint64_t one = 1;
    if (wake_.valid()) [[maybe_unused]]
      const auto n = ::write(wake_.get(), &one, sizeof(one));
  }
  // Work in order; between jobs, heartbeats both ways (the receiver drops a silent sender).
  void run(const std::stop_token& st) {
    TimePoint last_ping = clock_.now();
    while (!st.stop_requested()) {
      std::function<void()> f;
      {
        const std::lock_guard l(mutex_);
        if (!queue_.empty()) {
          f = std::move(queue_.front());
          queue_.pop_front();
        }
      }
      if (f) {
        f();
        continue;
      }
      if (clock_.now() - last_ping > std::chrono::seconds(5)) {
        (void)link_.send(kReceiver, kHeartbeat, Json{{"type", "PING"}});
        last_ping = clock_.now();
      }
      std::array<pollfd, 2> p{pollfd{wake_.get(), POLLIN, 0}, pollfd{link_.fd(), POLLIN, 0}};
      if (::poll(p.data(), 2, 1000) <= 0) continue;
      if ((p[0].revents & POLLIN) != 0) {
        std::uint64_t v = 0;
        [[maybe_unused]] const auto n = ::read(wake_.get(), &v, sizeof(v));
      }
      if ((p[1].revents & POLLIN) != 0) {
        auto m = link_.next(clock_.now());
        if (m && *m) {
          auto j = Json::parse((*m)->payload, nullptr, false);
          if (!j.is_discarded() && j.is_object() && j.value("type", "") == "PING")
            (void)link_.send((*m)->source, kHeartbeat, Json{{"type", "PONG"}});
        }
      }
    }
  }

  util::Clock& clock_;
  Link link_;
  std::string ip_;
  int port_;
  std::string transport_;
  std::int64_t media_session_ = 0;
  int request_id_ = 0;
  posix::UniqueFd wake_;
  std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
  std::jthread thread_;  // last: joined first
};

class Finder final : public CastFinder {
 public:
  explicit Finder(util::Clock& clock) : clock_(clock) {}
  ~Finder() override {
    searcher_.request_stop();
    if (searcher_.joinable()) searcher_.join();
  }
  void search() override {
    const std::lock_guard l(mutex_);
    if (searching_) return;
    searching_ = true;
    if (searcher_.joinable()) searcher_.join();  // the last search, finished
    searcher_ = std::jthread([this](const std::stop_token& st) {
      for (const auto& r : mdns_search(st)) add_receiver(r.name, r.id, r.ip, r.port);
      const std::lock_guard l2(mutex_);
      searching_ = false;
    });
  }
  [[nodiscard]] std::vector<api::FoundTv> found() const override {
    const std::lock_guard l(mutex_);
    std::vector<api::FoundTv> v;
    for (const auto& [id, e] : found_) v.push_back(e.tv);
    return v;
  }
  Result<std::unique_ptr<api::VideoTarget>> connect(const api::FoundTv& tv) override {
    int port = 8009;
    {
      const std::lock_guard l(mutex_);
      const auto it = found_.find(tv.id);
      if (it == found_.end()) return Error{ErrorCode::kNotFound, "that TV is not on the network now"};
      port = it->second.port;
    }
    auto t = std::make_unique<CastTarget>(clock_, tv.host, port);
    if (auto s = t->start(); !s) return s.error();
    return std::unique_ptr<api::VideoTarget>(std::move(t));
  }
  void add_receiver(const std::string& name, const std::string& id, const std::string& ip,
                    int port) override {
    const std::lock_guard l(mutex_);
    const std::string key = "cast:" + id;
    if (found_.size() >= 32 && !found_.contains(key)) return;
    found_[key] = Entry{api::FoundTv{key, name, "cast", ip}, port};
  }

 private:
  struct Entry {
    api::FoundTv tv;
    int port = 8009;
  };
  std::vector<Receiver> mdns_search(const std::stop_token& st) {
    std::vector<Receiver> out;
    posix::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!fd.valid()) return out;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(5353);
    ::inet_pton(AF_INET, "224.0.0.251", &to.sin_addr);
    const std::string q = mdns_query();
    for (int i = 0; i < 2; ++i)
      (void)::sendto(fd.get(), q.data(), q.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
    const TimePoint end = clock_.now() + std::chrono::milliseconds(2500);
    while (clock_.now() < end && !st.stop_requested() && out.size() < 32) {
      pollfd p{fd.get(), POLLIN, 0};
      if (::poll(&p, 1, 200) <= 0) continue;
      char buf[9000];
      const ssize_t n = ::recv(fd.get(), buf, sizeof(buf), 0);
      if (n <= 0) continue;
      for (auto& r : parse_mdns(std::string_view(buf, static_cast<std::size_t>(n))))
        out.push_back(std::move(r));
    }
    return out;
  }

  util::Clock& clock_;
  mutable std::mutex mutex_;
  std::map<std::string, Entry> found_;
  bool searching_ = false;
  std::jthread searcher_;  // last
};

}  // namespace

std::unique_ptr<CastFinder> make_cast_finder(util::Clock& clock) { return std::make_unique<Finder>(clock); }

}  // namespace huysync::backends::cast
