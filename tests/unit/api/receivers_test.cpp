#include "huysync/api/receivers.hpp"

#include <catch2/catch_test_macros.hpp>

#include "huysync/api/doctor.hpp"

#include "fake/fake_receivers.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;

TEST_CASE("receivers are sorted out of what is installed, configured and on the bus", "[api][receivers]") {
  api::ReceiverFacts f;
  auto none = api::receiver_states(f);
  REQUIRE(none.size() == 2);
  REQUIRE(none[0].id == "airplay");
  REQUIRE_FALSE(none[0].installed);
  REQUIRE(none[1].id == "spotify");

  f.installed = {"shairport-sync", "librespot"};
  f.configs["shairport-sync"] = R"(pa = { sink = "HuygenSync"; };)";
  f.configs["librespot"] = "ExecStart=/usr/bin/librespot --backend pulseaudio";
  f.players = {{"org.mpris.MediaPlayer2.ShairportSync", "Playing", "Nina Simone", "Feeling Good"},
               {"org.mpris.MediaPlayer2.vlc", "Playing", "x", "y"}};
  auto r = api::receiver_states(f);
  REQUIRE(r[0].program == "shairport-sync");
  REQUIRE(r[0].routed == true);
  REQUIRE(r[0].running);
  REQUIRE(r[0].playing);
  REQUIRE(r[0].title == "Feeling Good");
  REQUIRE(r[1].program == "librespot");
  REQUIRE(r[1].routed == false);  // plays somewhere else
  REQUIRE_FALSE(r[1].running);

  // spotifyd is preferred when both are there; its bus name carries an instance number.
  f.installed.push_back("spotifyd");
  f.players.push_back({"org.mpris.MediaPlayer2.spotifyd.instance4242", "Paused", "", ""});
  r = api::receiver_states(f);
  REQUIRE(r[1].program == "spotifyd");
  REQUIRE(r[1].running);
  REQUIRE_FALSE(r[1].playing);
  REQUIRE_FALSE(r[1].routed.has_value());  // its config could not be read
  const Json j = api::to_json(r[0]);
  REQUIRE(j["artist"] == "Nina Simone");
  REQUIRE_FALSE(api::to_json(r[1]).contains("routed"));
}

TEST_CASE("the doctor says when an installed receiver is not routed or not running",
          "[api][receivers][doctor]") {
  api::DoctorFacts d;
  api::ReceiverFacts f;
  f.installed = {"shairport-sync", "spotifyd"};
  f.configs["shairport-sync"] = "output_backend = alsa";
  d.receivers = api::receiver_states(f);
  std::vector<std::string> codes;
  for (const auto& x : api::diagnose(d)) codes.push_back(x.code);
  REQUIRE(std::find(codes.begin(), codes.end(), "receiver.airplay.not_routed") != codes.end());
  REQUIRE(std::find(codes.begin(), codes.end(), "receiver.airplay.not_running") != codes.end());
  REQUIRE(std::find(codes.begin(), codes.end(), "receiver.spotify.not_running") != codes.end());
  REQUIRE(std::find(codes.begin(), codes.end(), "receiver.spotify.not_routed") == codes.end());  // unknown
  // Nothing installed: nothing to say.
  d.receivers = api::receiver_states({});
  for (const auto& x : api::diagnose(d)) REQUIRE_FALSE(x.code.starts_with("receiver."));
}

TEST_CASE("receivers.list says what plays, and that Chromecast cannot be offered", "[api][receivers]") {
  backends::fake::FakeReceivers fake;
  api::Services s;
  s.receivers = &fake;
  ApiHarness h(s);
  const auto r = h.call("receivers.list")["result"];
  REQUIRE(r["looked"] == true);
  REQUIRE(r["receivers"][0]["title"] == "Feeling Good");
  REQUIRE(r["receivers"][1]["installed"] == false);
  REQUIRE(r["note"].get<std::string>().find("Chromecast") != std::string::npos);
  ApiHarness without;
  REQUIRE(without.call("receivers.list")["result"]["looked"] == false);
}

TEST_CASE("mqtt.status says off when there is no bridge, and what the bridge says otherwise", "[api][mqtt]") {
  ApiHarness off;
  const auto r = off.call("mqtt.status")["result"];
  REQUIRE(r["enabled"] == false);
  REQUIRE(r["connected"] == false);
  api::Services s;
  s.mqtt_status = [] { return Json{{"enabled", true}, {"connected", true}, {"broker", "broker.lan:1883"}}; };
  ApiHarness on(s);
  REQUIRE(on.call("mqtt.status")["result"]["broker"] == "broker.lan:1883");
}
