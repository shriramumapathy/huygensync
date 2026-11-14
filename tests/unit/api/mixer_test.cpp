// The mixer through the API: matrix, balance, polarity and solo; meters and spectrum in telemetry.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {
std::string kind(const Json& r) { return ApiHarness::error_kind(r); }

Json telemetry_frame(ApiHarness& h, bool spectrum) {
  h.events().clear();
  REQUIRE(kind(h.call("telemetry.subscribe", {{"rate_hz", 10}, {"spectrum", spectrum}})) == "ok");
  h.run(300ms);
  Json last;
  for (const auto& e : h.events()) {
    if (e.value("method", "") == "telemetry") last = e["params"];
  }
  REQUIRE(last.is_object());
  return last;
}

Json device_of(const Json& frame, const std::string& id) {
  for (const auto& d : frame["devices"]) {
    if (d["id"] == id) return d;
  }
  return Json();
}
}  // namespace

TEST_CASE("matrix, balance and polarity commands", "[api][mixer]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}})) == "ok");
  const DeviceId id{"spk0"};
  auto r = h.call("output.set_matrix", {{"id", "spk0"}, {"ll", 0.5}, {"lr", -0.25}, {"rl", 0}, {"rr", 1}});
  REQUIRE(kind(r) == "ok");
  REQUIRE(r["result"]["route"] == "custom");
  REQUIRE(r["result"]["matrix"] == Json{{"ll", 0.5}, {"lr", -0.25}, {"rl", 0.0}, {"rr", 1.0}});
  REQUIRE(h.engine().output(id)->params.mix.lr == -0.25F);

  REQUIRE(kind(h.call("output.set_balance", {{"id", "spk0"}, {"balance", -0.5}})) == "ok");
  REQUIRE(kind(h.call("output.set_polarity", {{"id", "spk0"}, {"inverted", true}})) == "ok");
  // A named route replaces the matrix and leaves balance and polarity alone.
  r = h.call("output.set_route", {{"id", "spk0"}, {"route", "mono"}});
  REQUIRE(r["result"]["route"] == "mono");
  REQUIRE(r["result"]["balance"] == -0.5);
  REQUIRE(r["result"]["inverted"] == true);
  const auto mix = h.engine().output(id)->params.mix;
  REQUIRE(mix.ll == 0.5F);
  REQUIRE(mix.rr == 0.5F);
  REQUIRE(mix.balance == -0.5F);
  REQUIRE(mix.inverted);

  const auto out = h.call("state.get")["result"]["outputs"]["spk0"];
  REQUIRE(out["route"] == "mono");
  REQUIRE(out["matrix"]["lr"] == 0.5);
  REQUIRE(out["balance"] == -0.5);
  REQUIRE(out["inverted"] == true);
  REQUIRE(out["solo"] == false);
}

TEST_CASE("finding_05_mixer_parameters_are_range_checked", "[api][mixer][regression]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  const auto before = h.engine().output(DeviceId{"spk0"})->params;
  REQUIRE(kind(h.call("output.set_matrix", {{"id", "spk0"}, {"ll", 1.5}, {"lr", 0}, {"rl", 0}, {"rr", 1}})) ==
          "out_of_range");
  REQUIRE(kind(h.call("output.set_matrix", {{"id", "spk0"}, {"ll", 1}, {"lr", 0}, {"rl", 0}})) ==
          "invalid_argument");
  REQUIRE(kind(h.call("output.set_matrix", {{"id", "spk0"}, {"ll", "1"}, {"lr", 0}, {"rl", 0}, {"rr", 1}})) ==
          "invalid_argument");
  REQUIRE(kind(h.call("output.set_balance", {{"id", "spk0"}, {"balance", 2}})) == "out_of_range");
  REQUIRE(kind(h.call("output.set_polarity", {{"id", "spk0"}, {"inverted", 1}})) == "invalid_argument");
  REQUIRE(kind(h.call("output.solo", {{"id", "spk0"}, {"solo", "yes"}})) == "invalid_argument");
  REQUIRE(kind(h.call("output.solo", {{"id", "spk9"}, {"solo", true}})) == "not_found");
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params == before);
}

TEST_CASE("solo silences the others until it ends or the soloed output leaves", "[api][mixer]") {
  ApiHarness h;
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}, {"params", {{"frequency", 900}}}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk2"}, {"latency_ms", 130}})) == "ok");
  const DeviceId a{"spk0"};
  const DeviceId b{"spk2"};
  h.run(3s);
  REQUIRE_FALSE(h.engine().output(b)->params.silent());

  REQUIRE(kind(h.call("output.solo", {{"id", "spk0"}, {"solo", true}})) == "ok");
  REQUIRE(h.engine().output(a)->params.solo_active);
  REQUIRE_FALSE(h.engine().output(a)->params.silent());
  REQUIRE(h.engine().output(b)->params.silent());
  h.run(6s);
  auto frame = telemetry_frame(h, false);
  REQUIRE(device_of(frame, "spk0")["meter"]["rms_db"][0].get<double>() > -40.0);
  REQUIRE(device_of(frame, "spk2")["meter"]["rms_db"][0].get<double>() < -80.0);

  // An output added while another is soloed starts silent.
  REQUIRE(kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 90}})) == "ok");
  REQUIRE(h.engine().output(DeviceId{"spk1"})->params.silent());

  // The soloed output leaving the group lets the others play again.
  REQUIRE(kind(h.call("group.remove", {{"id", "spk0"}})) == "ok");
  REQUIRE_FALSE(h.engine().output(b)->params.solo_active);
  REQUIRE_FALSE(h.engine().output(b)->params.silent());
  h.run(3s);
  frame = telemetry_frame(h, false);
  REQUIRE(device_of(frame, "spk2")["meter"]["rms_db"][0].get<double>() > -40.0);

  // Two soloed outputs both play; ending one keeps the other's solo in force.
  REQUIRE(kind(h.call("output.solo", {{"id", "spk1"}, {"solo", true}})) == "ok");
  REQUIRE(kind(h.call("output.solo", {{"id", "spk2"}, {"solo", true}})) == "ok");
  REQUIRE_FALSE(h.engine().output(b)->params.silent());
  REQUIRE(kind(h.call("output.solo", {{"id", "spk2"}, {"solo", false}})) == "ok");
  REQUIRE(h.engine().output(b)->params.silent());
  REQUIRE(kind(h.call("output.solo", {{"id", "spk1"}, {"solo", false}})) == "ok");
  REQUIRE_FALSE(h.engine().output(b)->params.silent());
}

TEST_CASE("telemetry carries meters, and a spectrum for the clients that ask", "[api][mixer]") {
  ApiHarness h;
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}, {"params", {{"frequency", 900}}}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}})) == "ok");
  h.run(4s);
  const auto plain = telemetry_frame(h, false);
  const auto d = device_of(plain, "spk0");
  REQUIRE(d["meter"]["peak_db"].size() == 2);
  REQUIRE(d["meter"]["peak_db"][0].get<double>() > -40.0);
  REQUIRE(d["meter"]["peak_db"][0].get<double>() <= 0.0);
  REQUIRE(d["meter"]["rms_db"][1].get<double>() < d["meter"]["peak_db"][1].get<double>());
  REQUIRE(d["meter"]["limiter_db"] == 0.0);
  REQUIRE_FALSE(d.contains("spectrum_db"));
  REQUIRE_FALSE(plain.contains("spectrum_hz"));

  const auto full = telemetry_frame(h, true);
  REQUIRE(full["spectrum_hz"].size() == 24);
  const auto s = device_of(full, "spk0")["spectrum_db"].get<std::vector<double>>();
  REQUIRE(s.size() == 24);
  const auto top = static_cast<std::size_t>(std::max_element(s.begin(), s.end()) - s.begin());
  const double centre = full["spectrum_hz"][top].get<double>();
  REQUIRE(centre > 800.0);  // the band that holds the 900 Hz tone
  REQUIRE(centre < 1027.0);

  // Halving the output's gain is 6 dB less on the meter.
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk0"}, {"gain", 0.5}})) == "ok");
  h.run(4s);
  const auto quieter = device_of(telemetry_frame(h, false), "spk0");
  const double drop = d["meter"]["rms_db"][0].get<double>() - quieter["meter"]["rms_db"][0].get<double>();
  REQUIRE(std::abs(drop - 6.02) < 0.2);
}

TEST_CASE("profiles keep the mixer, and profiles from before the matrix still load", "[api][mixer]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("output.set_matrix",
                      {{"id", "spk0"}, {"ll", 0.75}, {"lr", 0}, {"rl", 0.25}, {"rr", -1}})) == "ok");
  REQUIRE(kind(h.call("output.set_balance", {{"id", "spk0"}, {"balance", 0.25}})) == "ok");
  REQUIRE(kind(h.call("output.set_polarity", {{"id", "spk0"}, {"inverted", true}})) == "ok");
  REQUIRE(kind(h.call("output.solo", {{"id", "spk0"}, {"solo", true}})) == "ok");
  const auto saved = h.engine().output(DeviceId{"spk0"})->params.mix;
  REQUIRE(kind(h.call("group.save_profile", {{"name", "desk"}})) == "ok");
  REQUIRE(kind(h.call("output.set_route", {{"id", "spk0"}, {"route", "stereo"}})) == "ok");
  REQUIRE(kind(h.call("group.load_profile", {{"name", "desk"}})) == "ok");
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params.mix == saved);
  REQUIRE_FALSE(h.engine().output(DeviceId{"spk0"})->params.solo);  // solo is not part of a profile

  Json old{{"name", "old"},
           {"volume", 1.0},
           {"latency_mode", "balanced"},
           {"members", Json::array({Json{{"id", "spk1"},
                                         {"gain", 1.0},
                                         {"muted", false},
                                         {"route", "left"},
                                         {"trim_ms", 0.0},
                                         {"eq", Json::array()}}})}};
  h.profiles().profiles["old"] = old;
  REQUIRE(kind(h.call("group.load_profile", {{"name", "old"}})) == "ok");
  const auto mix = h.engine().output(DeviceId{"spk1"})->params.mix;
  REQUIRE(dsp::route_of(mix) == dsp::RouteMode::kLeft);
  REQUIRE(mix.balance == 0.0F);

  old["members"][0]["route"] = "custom";  // says custom, brings no matrix
  h.profiles().profiles["bad"] = old;
  REQUIRE(kind(h.call("group.load_profile", {{"name", "bad"}})) == "corrupt");
  old["members"][0]["matrix"] = Json{{"ll", 3.0}, {"lr", 0.0}, {"rl", 0.0}, {"rr", 1.0}};
  h.profiles().profiles["bad"] = old;
  REQUIRE(kind(h.call("group.load_profile", {{"name", "bad"}})) == "corrupt");
  REQUIRE(h.engine().outputs().size() == 1);  // a bad profile changes nothing
}
