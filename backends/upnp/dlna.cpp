#include "dlna.hpp"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include "huysync/util/clock.hpp"

#include "http_client.hpp"
#include "posix/unique_fd.hpp"
#include "upnp_logic.hpp"

namespace huysync::backends::upnp {
namespace {

constexpr int kTimeoutMs = 2000;

// One thread that runs posted work in order; joined on destruction (work still queued is dropped).
class Worker {
 public:
  Worker() : thread_([this](const std::stop_token& st) { run(st); }) {}
  ~Worker() {
    thread_.request_stop();
    wake_.notify_all();
  }
  void post(std::function<void()> f) {
    {
      const std::lock_guard l(mutex_);
      queue_.push_back(std::move(f));
    }
    wake_.notify_all();
  }

 private:
  void run(const std::stop_token& st) {
    for (;;) {
      std::function<void()> f;
      {
        std::unique_lock l(mutex_);
        wake_.wait(l, [&] { return !queue_.empty() || st.stop_requested(); });
        if (st.stop_requested()) return;
        f = std::move(queue_.front());
        queue_.pop_front();
      }
      f();
    }
  }
  std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<std::function<void()>> queue_;
  std::jthread thread_;  // last
};

Result<std::string> soap(util::Clock& clock, const std::string& url, const char* service, const char* action,
                         const std::vector<std::pair<std::string, std::string>>& args) {
  const std::string soap_action =
      std::string("\"urn:schemas-upnp-org:service:") + service + ":1#" + action + "\"";
  auto r = http_request(clock, "POST", url,
                        {{"Content-Type", "text/xml; charset=\"utf-8\""}, {"SOAPACTION", soap_action}},
                        soap_body(service, action, args), kTimeoutMs, kMaxReply);
  if (!r) return r.error();
  if (r->status != 200) {
    const auto why = xml_text(r->body, "errorDescription").value_or("error " + std::to_string(r->status));
    return Error{ErrorCode::kUnavailable, std::string(action) + ": " + why};
  }
  return r->body;
}

class DlnaTarget final : public api::VideoTarget {
 public:
  DlnaTarget(Renderer r, util::Clock& clock) : r_(std::move(r)), clock_(clock) {}

  void load(const std::string& url, const api::MediaInfo& info, double /*start_s*/, api::Done done) override {
    worker_.post([this, url, title = info.title, mime = mime_of(info), done = std::move(done)] {
      (void)av("Stop", {});  // a TV still showing something else
      if (auto s = av("SetAVTransportURI", {{"InstanceID", "0"},
                                            {"CurrentURI", url},
                                            {"CurrentURIMetaData", didl_video(title, url, mime)}});
          !s)
        return done(s.error());
      if (!r_.rendering.empty())
        (void)soap(clock_, r_.rendering, "RenderingControl", "SetMute",
                   {{"InstanceID", "0"}, {"Channel", "Master"}, {"DesiredMute", "1"}});
      // Most TVs take a seek only once they play: the session seeks to `start_s` when this one reports
      // playing somewhere else.
      if (auto s = av("Play", {{"InstanceID", "0"}, {"Speed", "1"}}); !s) return done(s.error());
      cached_state_ = "TRANSITIONING";
      done(ok_status());
    });
  }
  void play(api::Done done) override {
    simple("Play", {{"InstanceID", "0"}, {"Speed", "1"}}, std::move(done));
  }
  void pause(api::Done done) override { simple("Pause", {{"InstanceID", "0"}}, std::move(done)); }
  void stop(api::Done done) override { simple("Stop", {{"InstanceID", "0"}}, std::move(done)); }
  void seek(double s, api::Done done) override {
    simple("Seek", {{"InstanceID", "0"}, {"Unit", "REL_TIME"}, {"Target", format_rel_time(s)}},
           std::move(done));
  }
  void position(std::function<void(Result<api::TvPosition>)> done) override {
    worker_.post([this, done = std::move(done)] {
      // The transport state every tenth time (it changes seldom); the position each time.
      if (polls_++ % 10 == 0) cached_state_ = state();
      const TimePoint t0 = clock_.now();
      auto r = av("GetPositionInfo", {{"InstanceID", "0"}});
      const TimePoint t1 = clock_.now();
      if (!r) return done(r.error());
      const auto rel = xml_text(*r, "RelTime");
      const auto s = rel ? parse_rel_time(*rel) : std::nullopt;
      if (!s) return done(Error{ErrorCode::kUnsupported, "the TV does not say where it is"});
      api::TvPosition p;
      p.playing = cached_state_ == "PLAYING";
      p.media_s = *s;
      p.resolution_s = 1.0;
      p.at = t0 + (t1 - t0) / 2;  // the TV answered somewhere in between
      done(p);
    });
  }

 private:
  static std::string mime_of(const api::MediaInfo& info) {
    if (info.container.find("matroska") != std::string::npos) return "video/x-matroska";
    if (info.container.find("mp4") != std::string::npos) return "video/mp4";
    if (info.container.find("avi") != std::string::npos) return "video/x-msvideo";
    if (info.container.find("mpegts") != std::string::npos) return "video/mp2t";
    return "video/*";
  }
  Result<std::string> av(const char* action, const std::vector<std::pair<std::string, std::string>>& args) {
    return soap(clock_, r_.av_transport, "AVTransport", action, args);
  }
  std::string state() {
    auto r = av("GetTransportInfo", {{"InstanceID", "0"}});
    return r ? xml_text(*r, "CurrentTransportState").value_or("") : "";
  }
  void simple(const char* action, std::vector<std::pair<std::string, std::string>> args, api::Done done) {
    worker_.post([this, action, args = std::move(args), done = std::move(done)] {
      auto r = av(action, args);
      if (std::string(action) != "Seek")
        cached_state_ = std::string(action) == "Play" ? "PLAYING" : "PAUSED_PLAYBACK";
      done(r ? ok_status() : Status(r.error()));
    });
  }

  Renderer r_;
  util::Clock& clock_;
  std::string cached_state_;
  unsigned polls_ = 0;
  Worker worker_;  // last: joined first, before what it uses goes
};

class Finder final : public DlnaFinder {
 public:
  explicit Finder(util::Clock& clock) : clock_(clock) {}
  void search() override {
    {
      const std::lock_guard l(mutex_);
      if (searching_) return;
      searching_ = true;
    }
    worker_.post([this] {
      for (const auto& loc : ssdp_search(clock_)) add_location(loc);
      const std::lock_guard l(mutex_);
      searching_ = false;
    });
  }
  [[nodiscard]] std::vector<api::FoundTv> found() const override {
    const std::lock_guard l(mutex_);
    std::vector<api::FoundTv> v;
    for (const auto& [id, t] : found_) v.push_back(t.tv);
    return v;
  }
  Result<std::unique_ptr<api::VideoTarget>> connect(const api::FoundTv& tv) override {
    const std::lock_guard l(mutex_);
    const auto it = found_.find(tv.id);
    if (it == found_.end()) return Error{ErrorCode::kNotFound, "that TV is not on the network now"};
    return std::unique_ptr<api::VideoTarget>(std::make_unique<DlnaTarget>(it->second.renderer, clock_));
  }
  void add_location(const std::string& location) override {
    auto r = http_request(clock_, "GET", location, {}, "", kTimeoutMs, kMaxDescription);
    if (!r || r->status != 200) return;
    auto renderer = parse_description(r->body, location);
    if (!renderer) return;
    const auto url = parse_http_url(location);
    const std::string id = "dlna:" + renderer->udn;
    const std::lock_guard l(mutex_);
    if (found_.size() >= 32 && !found_.contains(id)) return;
    found_[id] = Entry{api::FoundTv{id, renderer->name, "dlna", url ? url->host : ""}, *renderer};
  }

 private:
  struct Entry {
    api::FoundTv tv;
    Renderer renderer;
  };
  // Asks the network who renders media, and lists where each describes itself (2.5 s).
  static std::vector<std::string> ssdp_search(util::Clock& clock) {
    std::vector<std::string> out;
    posix::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!fd.valid()) return out;
    const unsigned char ttl = 2;
    ::setsockopt(fd.get(), IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof(ttl));
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(1900);
    ::inet_pton(AF_INET, "239.255.255.250", &to.sin_addr);
    const std::string msg =
        "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\n"
        "ST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n";
    for (int i = 0; i < 2; ++i)
      (void)::sendto(fd.get(), msg.data(), msg.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof(to));
    std::set<std::string> seen;
    const TimePoint end = clock.now() + std::chrono::milliseconds(2500);
    while (clock.now() < end && seen.size() < 32) {
      pollfd p{fd.get(), POLLIN, 0};
      if (::poll(&p, 1, 200) <= 0) continue;
      char buf[2048];
      const ssize_t n = ::recv(fd.get(), buf, sizeof(buf), 0);
      if (n <= 0) continue;
      const auto loc = ssdp_header(std::string_view(buf, static_cast<std::size_t>(n)), "LOCATION");
      if (loc && loc->size() < 512 && loc->starts_with("http://") && seen.insert(*loc).second)
        out.push_back(*loc);
    }
    return out;
  }

  util::Clock& clock_;
  mutable std::mutex mutex_;
  std::map<std::string, Entry> found_;
  bool searching_ = false;
  Worker worker_;  // last
};

}  // namespace

std::unique_ptr<DlnaFinder> make_dlna_finder(util::Clock& clock) { return std::make_unique<Finder>(clock); }

}  // namespace huysync::backends::upnp
