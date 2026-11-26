#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "fake/fake_watch.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;
using backends::fake::FakeMediaReader;
using backends::fake::FakeMediaServer;
using backends::fake::FakeTv;
using backends::fake::FakeTvFinder;

namespace {

std::string kind(const Json& r) { return ApiHarness::error_kind(r); }

// The media time heard, from the last telemetry frame.
double heard(ApiHarness& h) {
  for (auto it = h.events().rbegin(); it != h.events().rend(); ++it) {
    const Json& e = *it;
    if (e.value("method", "") == "telemetry" && e["params"].contains("watch"))
      return e["params"]["watch"]["position_s"].get<double>();
  }
  return -1.0;
}

struct Watch {
  std::unique_ptr<FakeMediaReader> media;
  FakeMediaServer server;
  std::unique_ptr<FakeTvFinder> finder;
  std::unique_ptr<ApiHarness> h;
  explicit Watch(std::optional<FakeTv::Config> tv = std::nullopt, const std::string& tv_kind = "cast") {
    h = std::make_unique<ApiHarness>(api::Services{}, [&](ApiHarness& hh, api::Services& s) {
      media = std::make_unique<FakeMediaReader>(hh.rig().clock());
      s.media = media.get();
      s.media_server = &server;
      if (tv) {
        finder = std::make_unique<FakeTvFinder>(hh.rig().clock(), *tv, tv_kind);
        s.tv_finders.push_back(finder.get());
      }
    });
    REQUIRE(kind(h->call("group.add", {{"id", "spk0"}, {"latency_ms", 60}})) == "ok");
    REQUIRE(kind(h->call("telemetry.subscribe", {{"rate_hz", 10}})) == "ok");
  }
};

}  // namespace

TEST_CASE("a video opens, plays its sound on the group, pauses and goes on from where it was",
          "[api][watch]") {
  Watch w;
  auto& h = *w.h;
  REQUIRE(kind(h.call("watch.open", {{"path", "/films/missing.mkv"}})) == "not_found");
  const auto o = h.call("watch.open", {{"path", "/films/Film.mkv"}});
  REQUIRE(kind(o) == "ok");
  REQUIRE(o["result"]["title"] == "Film");
  REQUIRE(o["result"]["video"]["codec"] == "h264");
  REQUIRE(o["result"]["media_url"] == "http://127.0.0.1:9/media/token");
  REQUIRE(w.server.published == "/films/Film.mkv");
  REQUIRE(w.server.shared.empty());  // not on the network: the picture plays on this computer

  REQUIRE(kind(h.call("watch.play")) == "ok");
  REQUIRE(h.call("state.get")["result"]["source"]["kind"] == "watch");
  h.run(3s);
  const double after3 = heard(h);
  INFO("heard after 3 s: " << after3);
  REQUIRE(after3 > 2.4);  // 3 s less the group's latency
  REQUIRE(after3 < 3.0);

  REQUIRE(kind(h.call("watch.pause")) == "ok");
  const double at = h.call("state.get")["result"]["watch"]["paused_at"].get<double>();
  REQUIRE(std::abs(at - after3) < 0.2);
  REQUIRE(h.call("state.get")["result"]["source"]["kind"] == "");
  h.run(2s);
  REQUIRE(kind(h.call("watch.play")) == "ok");
  REQUIRE(std::abs(w.media->opened_at.back() - at) < 1e-9);  // on from where it was

  REQUIRE(kind(h.call("watch.seek", {{"s", 120.0}})) == "ok");
  REQUIRE(w.media->opened_at.back() == 120.0);
  h.run(2s);
  REQUIRE(heard(h) > 120.5);

  REQUIRE(kind(h.call("watch.stop")) == "ok");
  REQUIRE(w.server.published.empty());
  REQUIRE_FALSE(h.call("state.get")["result"]["watch"]["open"].get<bool>());
}

TEST_CASE("the film ends; another source chosen while watching pauses it", "[api][watch]") {
  Watch w;
  auto& h = *w.h;
  w.media->duration_s = 5.0;
  REQUIRE(kind(h.call("watch.open", {{"path", "/films/Short.mp4"}})) == "ok");
  REQUIRE(kind(h.call("watch.play")) == "ok");
  h.run(8s);
  const auto st = h.call("state.get")["result"]["watch"];
  REQUIRE(st["ended"] == true);
  REQUIRE(st["playing"] == false);

  w.media->duration_s = 600.0;
  REQUIRE(kind(h.call("watch.open", {{"path", "/films/Long.mp4"}})) == "ok");
  REQUIRE(kind(h.call("watch.play")) == "ok");
  h.run(2s);
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  h.run(500ms);
  REQUIRE(h.call("state.get")["result"]["watch"]["playing"] == false);
}

TEST_CASE("on a TV, the sound starts when the TV does and follows its clock", "[api][watch][sim]") {
  FakeTv::Config tv;
  tv.startup = 1500ms;
  tv.ppm = 400.0;  // a TV whose clock runs fast: 0.4 ms a second
  Watch w(tv, "cast");
  auto& h = *w.h;
  const auto targets = h.call("watch.targets")["result"]["targets"];
  REQUIRE(targets.size() == 2);
  REQUIRE(targets[0]["id"] == "screen");
  REQUIRE(targets[1]["medium"] == "Wi-Fi: Google Cast");
  REQUIRE(kind(h.call("watch.open", {{"path", "/films/Film.mkv"}})) == "ok");
  REQUIRE(kind(h.call("watch.show_on", {{"target", "cast:living-room"}})) == "ok");
  REQUIRE(kind(h.call("watch.play")) == "ok");
  FakeTv& t = *w.finder->last;
  REQUIRE(t.loaded_url == "http://192.0.2.1:9/media/token");  // on the network, for the TV
  REQUIRE(t.muted);
  REQUIRE(w.server.shared == "192.0.2.50");
  REQUIRE(h.call("state.get")["result"]["source"]["kind"] != "watch");  // not before the TV plays
  h.run(5s);
  REQUIRE(h.call("state.get")["result"]["source"]["kind"] == "watch");
  // Over two minutes the TV runs 48 ms ahead; the sound keeps within the follower's 0.12 s of its picture.
  for (int i = 0; i < 24; ++i) {
    h.run(5s);
    const double gap = t.media_now() - heard(h);
    INFO("after " << (i + 2) * 5 << " s the TV is " << gap * 1000 << " ms ahead of the sound");
    REQUIRE(std::abs(gap) < 0.2);
  }
}

TEST_CASE("a DLNA TV's whole seconds still place its clock to a tenth of a second", "[api][watch][sim]") {
  FakeTv::Config tv;
  tv.whole_seconds = true;
  tv.startup = 2s;
  Watch w(tv, "dlna");
  auto& h = *w.h;
  REQUIRE(kind(h.call("watch.open", {{"path", "/films/Film.mkv"}})) == "ok");
  REQUIRE(kind(h.call("watch.show_on", {{"target", "dlna:living-room"}})) == "ok");
  REQUIRE(kind(h.call("watch.play")) == "ok");
  h.run(15s);
  const double gap = w.finder->last->media_now() - heard(h);
  INFO("the TV is " << gap * 1000 << " ms ahead of the sound");
  REQUIRE(std::abs(gap) < 0.16);
  // The picture delay the owner sets moves the sound with the picture.
  REQUIRE(kind(h.call("watch.picture_delay", {{"ms", 300}})) == "ok");
  h.run(20s);
  const double gap2 = w.finder->last->media_now() - 0.3 - heard(h);
  INFO("with a 300 ms picture delay the picture is " << gap2 * 1000 << " ms off the sound");
  REQUIRE(std::abs(gap2) < 0.16);
}

TEST_CASE("a TV that refuses is reported, and nothing plays", "[api][watch]") {
  FakeTv::Config tv;
  tv.refuse = true;
  Watch w(tv, "dlna");
  auto& h = *w.h;
  REQUIRE(kind(h.call("watch.open", {{"path", "/films/Film.mkv"}})) == "ok");
  REQUIRE(kind(h.call("watch.show_on", {{"target", "dlna:living-room"}})) == "ok");
  REQUIRE(kind(h.call("watch.play")) == "unavailable");
  const auto st = h.call("state.get")["result"]["watch"];
  REQUIRE(st["playing"] == false);
  REQUIRE(st["problem"].get<std::string>().find("refused") != std::string::npos);
  REQUIRE(kind(h.call("watch.show_on", {{"target", "dlna:kitchen"}})) == "not_found");
}

TEST_CASE("a paired phone cannot open a file, only control the video", "[api][watch]") {
  REQUIRE(api::restricted_method("watch.open"));
  REQUIRE_FALSE(api::restricted_method("watch.play"));
  REQUIRE_FALSE(api::restricted_method("watch.seek"));
}

TEST_CASE("a TV that starts at the beginning is sent where the film stood", "[api][watch][sim]") {
  FakeTv::Config tv;
  tv.whole_seconds = true;
  tv.ignores_start = true;
  Watch w(tv, "dlna");
  auto& h = *w.h;
  REQUIRE(kind(h.call("watch.open", {{"path", "/films/Film.mkv"}})) == "ok");
  REQUIRE(kind(h.call("watch.seek", {{"s", 300.0}})) == "ok");  // paused at 5:00
  REQUIRE(kind(h.call("watch.show_on", {{"target", "dlna:living-room"}})) == "ok");
  REQUIRE(kind(h.call("watch.play")) == "ok");
  h.run(12s);
  const double tv_at = w.finder->last->media_now();
  INFO("the TV is at " << tv_at << " s, the sound at " << heard(h) << " s");
  REQUIRE(tv_at > 300.0);
  REQUIRE(std::abs(tv_at - heard(h)) < 0.16);
}
