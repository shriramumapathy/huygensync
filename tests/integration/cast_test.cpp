#include "cast/cast.hpp"

#include <catch2/catch_test_macros.hpp>

#include <future>
#include <mutex>
#include <thread>

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include "huysync/api/protocol.hpp"
#include "huysync/util/system_clock.hpp"

#include "cast/cast_logic.hpp"
#include "posix/unique_fd.hpp"
#include "tls/tls.hpp"

using namespace huysync;
using namespace std::chrono_literals;
using api::Json;
namespace cast = backends::cast;

namespace {

// A Cast receiver on 127.0.0.1: TLS with its own certificate, the Default Media Receiver's messages.
class FakeReceiver {
 public:
  FakeReceiver() {
    auto ca = backends::tls::make_authority("fake-receiver", 1'800'000'000);
    REQUIRE(ca.ok());
    const std::vector<std::string> ips{"127.0.0.1"};
    auto srv = backends::tls::issue_server(*ca, ips, {}, 1'800'000'000);
    REQUIRE(srv.ok());
    auto tls = backends::tls::TlsServer::create(*srv, ca->cert_pem);
    REQUIRE(tls.ok());
    tls_ = *tls;
    fd_ = backends::posix::UniqueFd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::bind(fd_.get(), reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
    REQUIRE(::listen(fd_.get(), 4) == 0);
    socklen_t len = sizeof(a);
    ::getsockname(fd_.get(), reinterpret_cast<sockaddr*>(&a), &len);
    port = ntohs(a.sin_port);
    thread_ = std::jthread([this](const std::stop_token& st) { serve(st); });
  }
  int port = 0;
  std::mutex m;
  std::string content_id;
  double load_time = -1;
  bool muted = false;
  double current = 0.0;
  std::string state = "IDLE";
  std::vector<std::string> types;

 private:
  void serve(const std::stop_token& st) {
    while (!st.stop_requested()) {
      pollfd p{fd_.get(), POLLIN, 0};
      if (::poll(&p, 1, 100) <= 0) continue;
      backends::posix::UniqueFd c(::accept(fd_.get(), nullptr, nullptr));
      ::fcntl(c.get(), F_SETFL, O_NONBLOCK);
      auto s = tls_->accept(c.get());
      if (!s) continue;
      std::string in;
      while (!st.stop_requested()) {
        char buf[8192];
        const long r = (*s)->read(buf, sizeof(buf));
        if (r == 0 || r == backends::tls::TlsSession::kFail) break;
        if (r > 0) {
          in.append(buf, static_cast<std::size_t>(r));
        } else {
          pollfd q{c.get(), static_cast<short>((*s)->wants_write() ? POLLOUT : POLLIN), 0};
          ::poll(&q, 1, 50);
          continue;
        }
        while (in.size() >= 4 && in.size() >= 4 + cast::frame_length(in)) {
          const auto n = cast::frame_length(in);
          const auto msg = cast::decode_message(std::string_view(in).substr(4, n));
          in.erase(0, 4 + n);
          if (msg) reply(**s, c.get(), *msg);
        }
      }
    }
  }
  void send(backends::tls::TlsSession& s, int fd, const cast::CastMessage& to, const char* ns,
            const Json& j) {
    const std::string f = cast::encode_frame(cast::CastMessage{to.destination, to.source, ns, j.dump()});
    std::size_t done = 0;
    while (done < f.size()) {
      const long w = s.write(f.data() + done, f.size() - done);
      if (w > 0)
        done += static_cast<std::size_t>(w);
      else if (w == backends::tls::TlsSession::kFail)
        return;
      else {
        pollfd q{fd, POLLOUT, 0};
        ::poll(&q, 1, 50);
      }
    }
  }
  void reply(backends::tls::TlsSession& s, int fd, const cast::CastMessage& msg) {
    const auto j = Json::parse(msg.payload, nullptr, false);
    if (!j.is_object()) return;
    const std::string type = j.value("type", "");
    const int id = j.value("requestId", 0);
    const std::lock_guard l(m);
    types.push_back(type);
    const auto status = [&] {
      return Json{{"type", "MEDIA_STATUS"},
                  {"requestId", id},
                  {"status",
                   Json::array({{{"mediaSessionId", 7}, {"playerState", state}, {"currentTime", current}}})}};
    };
    if (type == "PING") send(s, fd, msg, "urn:x-cast:com.google.cast.tp.heartbeat", Json{{"type", "PONG"}});
    if (type == "LAUNCH")
      send(s, fd, msg, "urn:x-cast:com.google.cast.receiver",
           Json{{"type", "RECEIVER_STATUS"},
                {"requestId", id},
                {"status",
                 {{"applications", Json::array({{{"appId", "CC1AD845"}, {"transportId", "web-5"}}})}}}});
    if (type == "SET_VOLUME") {
      muted = j["volume"].value("muted", false);
      send(
          s, fd, msg, "urn:x-cast:com.google.cast.receiver",
          Json{{"type", "RECEIVER_STATUS"}, {"requestId", id}, {"status", {{"volume", {{"muted", muted}}}}}});
    }
    if (type == "LOAD") {
      content_id = j["media"].value("contentId", "");
      load_time = j.value("currentTime", -1.0);
      state = "PLAYING";
      current = load_time;
      send(s, fd, msg, "urn:x-cast:com.google.cast.media", status());
    }
    if (type == "GET_STATUS" || type == "PLAY" || type == "PAUSE" || type == "SEEK") {
      if (type == "PAUSE") state = "PAUSED";
      if (type == "PLAY") state = "PLAYING";
      if (type == "SEEK") current = j.value("currentTime", 0.0);
      send(s, fd, msg, "urn:x-cast:com.google.cast.media", status());
    }
  }
  std::shared_ptr<backends::tls::TlsServer> tls_;
  backends::posix::UniqueFd fd_;
  std::jthread thread_;
};

template <typename T>
T ready(std::future<T>& f) {
  REQUIRE(f.wait_for(10s) == std::future_status::ready);
  return f.get();
}

}  // namespace

TEST_CASE("a Cast receiver is reached over TLS, muted, given the video and asked where it is",
          "[cast][integration][watch]") {
  FakeReceiver rx;
  util::SystemClock clock;
  auto finder = cast::make_cast_finder(clock);
  finder->add_receiver("Fake Chromecast", "f00d", "127.0.0.1", rx.port);
  const auto found = finder->found();
  REQUIRE(found.size() == 1);
  REQUIRE(found[0].id == "cast:f00d");
  auto target = finder->connect(found[0]);
  REQUIRE(target.ok());
  auto& t = **target;

  api::MediaInfo info;
  info.title = "Film";
  info.container = "mov,mp4,m4a,3gp,3g2,mj2";
  info.video_codec = "h264";
  std::promise<Status> loaded;
  auto lf = loaded.get_future();
  t.load("http://127.0.0.1:9/media/abc", info, 12.5, [&](Status s) { loaded.set_value(s); });
  REQUIRE(ready(lf).ok());
  {
    const std::lock_guard l(rx.m);
    REQUIRE(rx.content_id == "http://127.0.0.1:9/media/abc");
    REQUIRE(rx.load_time == 12.5);
    REQUIRE(rx.muted);
    rx.current = 64.125;
  }
  std::promise<Result<api::TvPosition>> pos;
  auto pf = pos.get_future();
  t.position([&](Result<api::TvPosition> p) { pos.set_value(std::move(p)); });
  const auto p = ready(pf);
  REQUIRE(p.ok());
  REQUIRE(p->playing);
  REQUIRE(p->media_s == 64.125);  // to the millisecond
  REQUIRE(p->resolution_s == 0.0);

  std::promise<Status> sought;
  auto sf = sought.get_future();
  t.seek(100.0, [&](Status s) { sought.set_value(s); });
  REQUIRE(ready(sf).ok());
  std::promise<Status> paused;
  auto paf = paused.get_future();
  t.pause([&](Status s) { paused.set_value(s); });
  REQUIRE(ready(paf).ok());
  const std::lock_guard l(rx.m);
  REQUIRE(rx.current == 100.0);
  REQUIRE(rx.state == "PAUSED");
}

TEST_CASE("a Cast receiver that is not there is reported", "[cast][integration][watch]") {
  util::SystemClock clock;
  auto finder = cast::make_cast_finder(clock);
  finder->add_receiver("Gone", "dead", "127.0.0.1", 1);  // nothing listens on port 1
  REQUIRE_FALSE(finder->connect(finder->found().at(0)).ok());
}
