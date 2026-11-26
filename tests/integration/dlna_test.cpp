#include "upnp/dlna.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include "huysync/util/system_clock.hpp"

#include "posix/unique_fd.hpp"
#include "upnp/upnp_logic.hpp"

using namespace huysync;
using namespace std::chrono_literals;

namespace {

// A DLNA renderer on 127.0.0.1: a description, AVTransport and RenderingControl, one request per connection.
class FakeRenderer {
 public:
  FakeRenderer() {
    fd_ = backends::posix::UniqueFd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    REQUIRE(::bind(fd_.get(), reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0);
    REQUIRE(::listen(fd_.get(), 8) == 0);
    socklen_t len = sizeof(a);
    ::getsockname(fd_.get(), reinterpret_cast<sockaddr*>(&a), &len);
    port = ntohs(a.sin_port);
    thread_ = std::jthread([this](const std::stop_token& st) { loop(st); });
  }
  std::string location() const { return "http://127.0.0.1:" + std::to_string(port) + "/desc.xml"; }

  std::uint16_t port = 0;
  std::mutex m;
  std::vector<std::string> actions;
  std::string uri, metadata, state = "STOPPED", seek_target;
  bool muted = false;
  double position = 0.0;
  bool refuse_play = false;

 private:
  void loop(const std::stop_token& st) {
    while (!st.stop_requested()) {
      pollfd p{fd_.get(), POLLIN, 0};
      if (::poll(&p, 1, 100) <= 0) continue;
      backends::posix::UniqueFd c(::accept(fd_.get(), nullptr, nullptr));
      if (!c.valid()) continue;
      std::string in;
      for (;;) {
        char buf[4096];
        const ssize_t n = ::recv(c.get(), buf, sizeof(buf), 0);
        if (n <= 0) break;
        in.append(buf, static_cast<std::size_t>(n));
        const auto he = in.find("\r\n\r\n");
        if (he == std::string::npos) continue;
        const auto cl = backends::upnp::ssdp_header(in.substr(0, he), "Content-Length");
        if (!cl || in.size() >= he + 4 + std::stoul(*cl)) break;
      }
      const std::string reply = answer(in);
      (void)::send(c.get(), reply.data(), reply.size(), MSG_NOSIGNAL);
    }
  }
  static std::string http(int status, const std::string& body) {
    return "HTTP/1.1 " + std::to_string(status) +
           " X\r\nContent-Type: text/xml\r\nContent-Length: " + std::to_string(body.size()) +
           "\r\nConnection: close\r\n\r\n" + body;
  }
  std::string answer(const std::string& req) {
    const std::lock_guard l(m);
    if (req.starts_with("GET /desc.xml")) {
      return http(200,
                  "<root><device><deviceType>urn:schemas-upnp-org:device:MediaRenderer:1</deviceType>"
                  "<friendlyName>Fake TV</friendlyName><UDN>uuid:fake-tv</UDN><serviceList>"
                  "<service><serviceType>urn:schemas-upnp-org:service:AVTransport:1</serviceType>"
                  "<controlURL>/av</controlURL></service>"
                  "<service><serviceType>urn:schemas-upnp-org:service:RenderingControl:1</serviceType>"
                  "<controlURL>/rc</controlURL></service></serviceList></device></root>");
    }
    const auto he = req.find("\r\n\r\n");
    const auto action_h = backends::upnp::ssdp_header(req.substr(0, he), "SOAPACTION").value_or("");
    const auto action = action_h.substr(action_h.find('#') + 1, action_h.size() - action_h.find('#') - 2);
    const std::string body = req.substr(he + 4);
    actions.push_back(action);
    const auto ok = [&](const std::string& inner = "") {
      return http(200, "<s:Envelope><s:Body><u:" + action + "Response>" + inner + "</u:" + action +
                           "Response></s:Body></s:Envelope>");
    };
    if (action == "SetMute") {
      muted = backends::upnp::xml_text(body, "DesiredMute") == "1";
      return ok();
    }
    if (action == "SetAVTransportURI") {
      uri = backends::upnp::xml_text(body, "CurrentURI").value_or("");
      metadata = backends::upnp::xml_text(body, "CurrentURIMetaData").value_or("");
      return ok();
    }
    if (action == "Play") {
      if (refuse_play)
        return http(500,
                    "<s:Envelope><s:Body><s:Fault><detail><UPnPError><errorCode>701</errorCode>"
                    "<errorDescription>Transition not available</errorDescription></UPnPError></detail>"
                    "</s:Fault></s:Body></s:Envelope>");
      state = "PLAYING";
      return ok();
    }
    if (action == "Pause") return state = "PAUSED_PLAYBACK", ok();
    if (action == "Stop") return state = "STOPPED", ok();
    if (action == "Seek") return seek_target = backends::upnp::xml_text(body, "Target").value_or(""), ok();
    if (action == "GetTransportInfo")
      return ok("<CurrentTransportState>" + state + "</CurrentTransportState>");
    if (action == "GetPositionInfo")
      return ok("<RelTime>" + backends::upnp::format_rel_time(position) + "</RelTime>");
    return http(500, "");
  }
  backends::posix::UniqueFd fd_;
  std::jthread thread_;
};

template <typename T>
T wait_for(std::future<T>& f) {
  REQUIRE(f.wait_for(5s) == std::future_status::ready);
  return f.get();
}

}  // namespace

TEST_CASE("a DLNA TV is found from its description, muted, given the video and steered",
          "[upnp][integration][watch]") {
  FakeRenderer tv;
  util::SystemClock clock;
  auto finder = backends::upnp::make_dlna_finder(clock);
  finder->add_location(tv.location());
  const auto found = finder->found();
  REQUIRE(found.size() == 1);
  REQUIRE(found[0].name == "Fake TV");
  REQUIRE(found[0].id == "dlna:uuid:fake-tv");
  REQUIRE(found[0].host == "127.0.0.1");
  auto target = finder->connect(found[0]);
  REQUIRE(target.ok());
  auto& t = **target;

  api::MediaInfo info;
  info.title = "A film & more";
  info.container = "matroska,webm";
  std::promise<Status> loaded;
  auto lf = loaded.get_future();
  t.load("http://127.0.0.1:9/media/abc", info, 0.0, [&](Status s) { loaded.set_value(s); });
  REQUIRE(wait_for(lf).ok());
  {
    const std::lock_guard l(tv.m);
    REQUIRE(tv.uri == "http://127.0.0.1:9/media/abc");
    REQUIRE(tv.metadata.find("A film &amp; more") != std::string::npos);
    REQUIRE(tv.metadata.find("video/x-matroska") != std::string::npos);
    REQUIRE(tv.muted);  // only the picture plays on the TV
    REQUIRE(tv.state == "PLAYING");
    tv.position = 42.0;
  }
  std::promise<Result<api::TvPosition>> pos;
  auto pf = pos.get_future();
  t.position([&](Result<api::TvPosition> p) { pos.set_value(std::move(p)); });
  const auto p = wait_for(pf);
  REQUIRE(p.ok());
  REQUIRE(p->playing);
  REQUIRE(p->media_s == 42.0);
  REQUIRE(p->resolution_s == 1.0);

  std::promise<Status> sought;
  auto sf = sought.get_future();
  t.seek(3725.0, [&](Status s) { sought.set_value(s); });
  REQUIRE(wait_for(sf).ok());
  std::promise<Status> paused;
  auto paf = paused.get_future();
  t.pause([&](Status s) { paused.set_value(s); });
  REQUIRE(wait_for(paf).ok());
  const std::lock_guard l(tv.m);
  REQUIRE(tv.seek_target == "1:02:05");
  REQUIRE(tv.state == "PAUSED_PLAYBACK");
}

TEST_CASE("a DLNA TV that refuses says why", "[upnp][integration][watch]") {
  FakeRenderer tv;
  tv.refuse_play = true;
  util::SystemClock clock;
  auto finder = backends::upnp::make_dlna_finder(clock);
  finder->add_location(tv.location());
  auto target = finder->connect(finder->found().at(0));
  REQUIRE(target.ok());
  std::promise<Status> loaded;
  auto lf = loaded.get_future();
  (*target)->load("http://127.0.0.1:9/media/abc", api::MediaInfo{}, 0.0,
                  [&](Status s) { loaded.set_value(s); });
  const auto s = wait_for(lf);
  REQUIRE_FALSE(s.ok());
  REQUIRE(s.error().message.find("Transition not available") != std::string::npos);
  // An address that does not describe a renderer adds nothing.
  finder->add_location("http://127.0.0.1:1/nothing.xml");
  REQUIRE(finder->found().size() == 1);
}
