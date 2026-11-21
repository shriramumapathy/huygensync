#include <catch2/catch_test_macros.hpp>

#include "mqtt/home_assistant.hpp"
#include "mqtt/mqtt_codec.hpp"

using namespace huysync;
using namespace huysync::backends::mqtt;
using api::Json;

TEST_CASE("mqtt_01_packets_are_built_as_the_standard_says", "[mqtt]") {
  ConnectOptions o;
  o.client_id = "huysync-x";
  o.keepalive_s = 30;
  o.will = Will{"huysync/x/status", "offline", true};
  o.user = "ha";
  o.password = "secret";
  const auto c = connect(o);
  REQUIRE(static_cast<unsigned char>(c[0]) == 0x10);
  REQUIRE(c.substr(2, 7) == std::string("\x00\x04MQTT\x04", 7));
  REQUIRE(static_cast<unsigned char>(c[9]) == (0x02 | 0x04 | 0x08 | 0x20 | 0x80 | 0x40));
  REQUIRE(c.find("secret") != std::string::npos);
  REQUIRE(publish("a/b", "hi", 0, true) == std::string("\x31\x07\x00\x03"
                                                       "a/bhi",
                                                       9));
  REQUIRE(publish("a", "x", 1, false, 0x0102) == std::string("\x32\x06\x00\x01"
                                                             "a\x01\x02x",
                                                             8));
  REQUIRE(subscribe(5, {"t/#"}) == std::string("\x82\x08\x00\x05\x00\x03t/#\x01", 10));
  // A long payload needs a two-byte remaining length (2 + 1 + 200 = 203 bytes).
  const auto big = publish("t", std::string(200, 'z'), 0, false);
  REQUIRE(static_cast<unsigned char>(big[1]) == (203 % 128 | 0x80));
  REQUIRE(static_cast<unsigned char>(big[2]) == 203 / 128);
}

TEST_CASE("mqtt_02_the_decoder_takes_bytes_as_they_come_and_refuses_nonsense", "[mqtt]") {
  Decoder d;
  std::string in = std::string("\x20\x02\x00\x00", 4) + publish("x/set", "ON", 1, false, 9);
  std::string first = in.substr(0, 5);
  auto got = d.feed(first);  // CONNACK and one byte of the next
  REQUIRE(got);
  REQUIRE(got->size() == 1);
  REQUIRE((*got)[0].type == Type::kConnack);
  REQUIRE(first.size() == 1);
  first += in.substr(5);
  got = d.feed(first);
  REQUIRE(got->size() == 1);
  REQUIRE((*got)[0].topic == "x/set");
  REQUIRE((*got)[0].payload == "ON");
  REQUIRE((*got)[0].id == 9);
  std::string qos2("\x34\x04\x00\x01x\x00", 6);  // QoS 2: not used here
  REQUIRE_FALSE(d.feed(qos2));
  std::string huge("\x30\xFF\xFF\xFF\x7F", 5);
  REQUIRE_FALSE(Decoder{}.feed(huge));
  std::string connect_from_broker("\x10\x00", 2);
  REQUIRE_FALSE(Decoder{}.feed(connect_from_broker));
  REQUIRE(matches("a/+/set", "a/b/set"));
  REQUIRE(matches("a/#", "a/b/c"));
  REQUIRE_FALSE(matches("a/+/set", "a/b/c/set"));
  REQUIRE_FALSE(matches("a/b", "a/b/c"));
}

namespace {
HaSnapshot sample() {
  const Json state{{"zone", "main"},
                   {"engine", {{"volume", 0.42}}},
                   {"group", {{"night", true}, {"sleep_minutes", 0}, {"scene", {{"current", "Film"}}}}},
                   {"outputs", {{"bluealsa:AA:BB:CC:DD:EE:01", {{"name", "Kitchen"}, {"muted", false}}}}}};
  const Json group{
      {"group", {{"sync", {{"skew_ms", 0.734}}}}},
      {"members",
       Json::array(
           {{{"id", "bluealsa:AA:BB:CC:DD:EE:01"}, {"battery", 64}, {"health", {{"rating", "good"}}}}})}};
  const Json scenes{{"scenes", Json::array({{{"name", "Film"}}, {{"name", "Party"}}})}};
  const Json zones{{"zones", Json::array({{{"name", "main"}}, {{"name", "Garden"}}})}};
  return snapshot_from(state, group, scenes, zones);
}
}  // namespace

TEST_CASE("mqtt_03_home_assistant_sees_the_entities_and_their_states", "[mqtt][ha]") {
  const auto s = sample();
  const HaNames n;
  const auto d = discovery(s, n);
  const auto find = [&](const std::string& topic) {
    for (const auto& m : d)
      if (m.topic == topic) return Json::parse(m.payload);
    return Json();
  };
  const auto volume = find("homeassistant/number/huysync/volume/config");
  REQUIRE(volume["command_topic"] == "huysync/huysync/volume/set");
  REQUIRE(volume["availability_topic"] == "huysync/huysync/status");
  REQUIRE(find("homeassistant/select/huysync/scene/config")["options"] == Json::array({"Film", "Party"}));
  REQUIRE(find("homeassistant/sensor/huysync/bluealsa_aa_bb_cc_dd_ee_01_battery/config")["device_class"] ==
          "battery");
  REQUIRE(find("homeassistant/switch/huysync/bluealsa_aa_bb_cc_dd_ee_01_mute/config")["name"] ==
          "Kitchen mute");
  std::map<std::string, std::string> st;
  for (const auto& m : states(s, n)) st[m.topic] = m.payload;
  REQUIRE(st["huysync/huysync/status"] == "online");
  REQUIRE(st["huysync/huysync/volume/state"] == "42");
  REQUIRE(st["huysync/huysync/night/state"] == "ON");
  REQUIRE(st["huysync/huysync/sleep/state"] == "OFF");
  REQUIRE(st["huysync/huysync/scene/state"] == "Film");
  REQUIRE(st["huysync/huysync/sync/state"] == "0.73");
  REQUIRE(st["huysync/huysync/speaker/bluealsa_aa_bb_cc_dd_ee_01/battery/state"] == "64");
  REQUIRE(st["huysync/huysync/speaker/bluealsa_aa_bb_cc_dd_ee_01/health/state"] == "good");
}

TEST_CASE("mqtt_04_commands_become_api_requests_and_nothing_else", "[mqtt][ha]") {
  const auto s = sample();
  const HaNames n;
  const auto req = [&](const char* topic, const char* payload) { return command(topic, payload, s, n); };
  REQUIRE((*req("huysync/huysync/volume/set", "37")->request)["params"]["gain"] == 0.37);
  REQUIRE((*req("huysync/huysync/volume/set", "250")->request)["params"]["gain"] == 1.0);  // clamped
  REQUIRE((*req("huysync/huysync/night/set", "OFF")->request) ==
          Json{{"method", "group.night_mode"}, {"params", {{"on", false}}}});
  REQUIRE((*req("huysync/huysync/sleep/set", "ON")->request)["params"]["minutes"] == 30.0);
  REQUIRE((*req("huysync/huysync/scene/set", "Party")->request)["method"] == "scene.apply");
  REQUIRE(*req("huysync/huysync/zone/set", "Garden")->zone == "Garden");
  const auto mute = req("huysync/huysync/speaker/bluealsa_aa_bb_cc_dd_ee_01/mute/set", "ON");
  REQUIRE((*mute->request)["params"]["id"] == "bluealsa:AA:BB:CC:DD:EE:01");
  REQUIRE((*mute->request)["params"]["muted"] == true);
  // Anything else is ignored: unknown scenes, speakers, words, topics; a stop is not among the commands.
  REQUIRE_FALSE(req("huysync/huysync/scene/set", "Rave"));
  REQUIRE_FALSE(req("huysync/huysync/speaker/nobody/mute/set", "ON"));
  REQUIRE_FALSE(req("huysync/huysync/night/set", "maybe"));
  REQUIRE_FALSE(req("huysync/huysync/volume/set", "loud"));
  REQUIRE_FALSE(req("huysync/huysync/shutdown/set", "ON"));
  REQUIRE_FALSE(req("other/huysync/night/set", "ON"));
}

TEST_CASE("mqtt_07_answers_not_here_yet_or_odd_are_taken_as_they_are", "[mqtt][ha]") {
  const auto s = snapshot_from(Json(), Json(), Json(), Json());  // nothing has answered yet
  REQUIRE(s.speakers.empty());
  REQUIRE(s.zones == std::vector<std::string>{"main"});
  const auto odd = snapshot_from(Json{{"outputs", 3}},
                                 Json{{"members", Json::array({1, Json{{"id", 2}}})}, {"group", "x"}},
                                 Json{{"scenes", "x"}}, Json{{"zones", Json::array({"main"})}});
  REQUIRE(odd.speakers.empty());
  REQUIRE(odd.scenes.empty());
}
