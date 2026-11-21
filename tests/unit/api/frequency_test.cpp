// Frequency control through the API: crossover, roles and layouts, presets, bypass, copy, the response
// curve and the group's equaliser.
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "huysync/dsp/eq_presets.hpp"
#include "huysync/dsp/layout.hpp"
#include "huysync/dsp/response.hpp"

#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {
std::string kind(const Json& r) { return ApiHarness::error_kind(r); }

double rms_db(ApiHarness& h, const std::string& id) {
  h.events().clear();
  REQUIRE(kind(h.call("telemetry.subscribe", {{"rate_hz", 10}})) == "ok");
  h.run(300ms);
  double level = 1.0;
  for (const auto& e : h.events()) {
    if (e.value("method", "") != "telemetry") continue;
    for (const auto& d : e["params"]["devices"]) {
      if (d["id"] == id) level = d["meter"]["rms_db"][0].get<double>();
    }
  }
  REQUIRE(level <= 0.0);
  return level;
}

dsp::ChainParams params(ApiHarness& h, const char* id) { return h.engine().output(DeviceId{id})->params; }

const Json kOneBand =
    Json::array({Json{{"type", "peaking"}, {"frequency_hz", 1000}, {"q", 1.0}, {"gain_db", 6.0}}});
}  // namespace

TEST_CASE("crossover command: members that are left out keep their value", "[api][frequency]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  auto r = h.call("output.set_crossover", {{"id", "spk0"}, {"high_pass_hz", 80}});
  REQUIRE(kind(r) == "ok");
  REQUIRE(r["result"]["crossover"] == Json{{"high_pass_hz", 80.0}, {"low_pass_hz", 0.0}, {"slope_db", 24}});
  r = h.call("output.set_crossover", {{"id", "spk0"}, {"low_pass_hz", 5000}, {"slope_db", 48}});
  REQUIRE(r["result"]["crossover"] ==
          Json{{"high_pass_hz", 80.0}, {"low_pass_hz", 5000.0}, {"slope_db", 48}});
  REQUIRE(params(h, "spk0").crossover == dsp::CrossoverSettings{80.0F, 5000.0F, 48});
  REQUIRE(h.call("state.get")["result"]["outputs"]["spk0"]["crossover"]["slope_db"] == 48);
  REQUIRE(kind(h.call("output.set_crossover", {{"id", "spk0"}, {"high_pass_hz", 0}})) == "ok");
  REQUIRE(params(h, "spk0").crossover.high_pass_hz == 0.0F);
}

TEST_CASE("finding_05_frequency_parameters_are_range_checked", "[api][frequency][regression]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("output.set_crossover", {{"id", "spk0"}, {"high_pass_hz", 200}})) == "ok");
  const auto before = params(h, "spk0");
  const auto group_before = h.engine().group_eq().eq;
  const auto bad = [&](const char* method, Json p) { return kind(h.call(method, std::move(p))); };
  REQUIRE(bad("output.set_crossover", {{"id", "spk0"}, {"high_pass_hz", 10}}) == "out_of_range");
  REQUIRE(bad("output.set_crossover", {{"id", "spk0"}, {"low_pass_hz", 30000}}) == "out_of_range");
  REQUIRE(bad("output.set_crossover", {{"id", "spk0"}, {"low_pass_hz", 100}}) ==
          "out_of_range");  // below the high-pass
  REQUIRE(bad("output.set_crossover", {{"id", "spk0"}, {"slope_db", 36}}) == "out_of_range");
  REQUIRE(bad("output.set_crossover", {{"id", "spk0"}, {"slope_db", 24.5}}) == "invalid_argument");
  REQUIRE(bad("output.set_crossover", {{"id", "spk9"}, {"low_pass_hz", 100}}) == "not_found");
  REQUIRE(bad("output.set_role", {{"id", "spk0"}, {"role", "rear"}}) == "out_of_range");
  REQUIRE(bad("output.set_role", {{"id", "spk0"}, {"role", "sub"}, {"crossover_hz", 5}}) == "out_of_range");
  REQUIRE(bad("output.set_eq_preset", {{"id", "spk0"}, {"preset", "disco"}}) == "out_of_range");
  REQUIRE(bad("output.bypass_eq", {{"id", "spk0"}, {"bypass", 1}}) == "invalid_argument");
  REQUIRE(bad("output.copy_eq", {{"from", "spk9"}, {"to", "spk0"}}) == "not_found");
  REQUIRE(bad("output.copy_eq", {{"from", "spk0"}, {"to", "spk9"}}) == "not_found");
  REQUIRE(bad("output.response", {{"id", "spk0"}, {"points", 1}}) == "out_of_range");
  REQUIRE(bad("output.response", {{"id", "spk0"}, {"points", 100000}}) == "out_of_range");
  REQUIRE(bad("group.set_eq", {{"bands", kOneBand}, {"preset", "warm"}}) == "invalid_argument");
  Json loud = kOneBand;
  loud[0]["gain_db"] = 40;
  REQUIRE(bad("group.set_eq", {{"bands", loud}}) == "out_of_range");
  REQUIRE(bad("group.set_layout", {{"layout", "7.1"}}) == "out_of_range");  // 5.1 is one since P26
  REQUIRE(bad("group.set_layout", {{"layout", "stereo_sub"}, {"sub", "spk9"}}) == "not_found");
  REQUIRE(bad("group.set_layout", {{"layout", "stereo_sub"}, {"crossover_hz", 1e6}}) == "out_of_range");
  REQUIRE(params(h, "spk0") == before);
  REQUIRE(h.engine().group_eq().eq == group_before);
}

TEST_CASE("layout_02_layouts_and_roles_through_the_api", "[api][frequency]") {
  ApiHarness h;
  for (const char* id : {"spk0", "spk1", "spk2"}) REQUIRE(kind(h.call("group.add", {{"id", id}})) == "ok");
  REQUIRE(kind(h.call("output.set_balance", {{"id", "spk0"}, {"balance", 0.25}})) == "ok");
  REQUIRE(kind(h.call("output.set_polarity", {{"id", "spk2"}, {"inverted", true}})) == "ok");
  REQUIRE(kind(h.call("output.set_crossover", {{"id", "spk1"}, {"slope_db", 48}})) == "ok");
  REQUIRE(h.call("state.get")["result"]["group"]["layout"] == "stereo");

  auto r = h.call("group.set_layout", {{"layout", "pair_sub"}, {"crossover_hz", 90}});
  REQUIRE(kind(r) == "ok");
  REQUIRE(r["result"]["roles"] == Json{{"spk0", "left"}, {"spk1", "right"}, {"spk2", "sub"}});
  const auto expect = [&](const char* id, dsp::SpeakerRole role, bool with_sub, float hz,
                          std::uint8_t slope) {
    auto want = dsp::role_settings(role, hz, with_sub);
    want.crossover.slope_db = slope;
    const auto have = params(h, id);
    REQUIRE(have.mix.ll == want.mix.ll);
    REQUIRE(have.mix.lr == want.mix.lr);
    REQUIRE(have.mix.rl == want.mix.rl);
    REQUIRE(have.mix.rr == want.mix.rr);
    REQUIRE(have.crossover == want.crossover);
  };
  expect("spk0", dsp::SpeakerRole::kLeft, true, 90.0F, 24);
  expect("spk1", dsp::SpeakerRole::kRight, true, 90.0F, 48);  // the slope it had is kept
  expect("spk2", dsp::SpeakerRole::kSub, true, 90.0F, 24);
  REQUIRE(params(h, "spk0").mix.balance == 0.25F);  // balance and polarity are not part of a role
  REQUIRE(params(h, "spk2").mix.inverted);
  auto state = h.call("state.get")["result"];
  REQUIRE(state["group"]["layout"] == "pair_sub");
  REQUIRE(state["outputs"]["spk2"]["role"] == "sub");
  REQUIRE(state["outputs"]["spk2"]["crossover"]["low_pass_hz"] == 90.0);
  REQUIRE(state["outputs"]["spk0"]["crossover"]["high_pass_hz"] == 90.0);

  // The sub can be named, and its frequency defaults to 100 Hz.
  r = h.call("group.set_layout", {{"layout", "stereo_sub"}, {"sub", "spk0"}});
  REQUIRE(r["result"]["roles"] == Json{{"spk0", "sub"}, {"spk1", "full"}, {"spk2", "full"}});
  expect("spk0", dsp::SpeakerRole::kSub, true, 100.0F, 24);
  expect("spk2", dsp::SpeakerRole::kFull, true, 100.0F, 24);
  // Layouts without a sub take every crossover away.
  for (const auto& [layout, role] :
       {std::pair{"party", dsp::SpeakerRole::kCentre}, std::pair{"stereo", dsp::SpeakerRole::kFull}}) {
    REQUIRE(kind(h.call("group.set_layout", {{"layout", layout}, {"sub", "spk9"}})) ==
            "ok");  // no sub: ignored
    for (const char* id : {"spk0", "spk1", "spk2"}) expect(id, role, false, 100.0F, id[3] == '1' ? 48 : 24);
    REQUIRE(h.call("state.get")["result"]["group"]["layout"] == layout);
  }
  REQUIRE(kind(h.call("group.set_layout", {{"layout", "pair"}})) == "ok");
  expect("spk2", dsp::SpeakerRole::kLeft, false, 100.0F, 24);

  // One output's role on its own; anything a role does not describe reads as custom.
  r = h.call("output.set_role",
             {{"id", "spk1"}, {"role", "centre"}, {"with_sub", true}, {"crossover_hz", 120}});
  REQUIRE(r["result"]["role"] == "centre");
  expect("spk1", dsp::SpeakerRole::kCentre, true, 120.0F, 48);
  state = h.call("state.get")["result"];
  REQUIRE(state["group"]["layout"] == "custom");
  r = h.call("output.set_crossover", {{"id", "spk1"}, {"low_pass_hz", 4000}});
  REQUIRE(r["result"]["role"] == "custom");
  REQUIRE(kind(h.call("group.set_layout", {{"layout", "stereo"}})) == "ok");  // an empty or full group alike
  ApiHarness empty;
  REQUIRE(empty.call("group.set_layout", {{"layout", "pair_sub"}})["result"]["roles"] == Json::object());
}

TEST_CASE("a sub plays the lows and its satellites the rest", "[api][frequency]") {
  ApiHarness h;
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}, {"params", {{"frequency", 900}}}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk2"}, {"latency_ms", 130}})) == "ok");
  h.run(4s);
  const double full = rms_db(h, "spk0");
  REQUIRE(full > -40.0);
  REQUIRE(kind(h.call("group.set_layout", {{"layout", "stereo_sub"}})) == "ok");  // spk2 is the sub
  h.run(10s);  // the meter's RMS falls slowly: 76 dB takes it several seconds
  // 900 Hz is 3.17 octaves above the 100 Hz corner: a Linkwitz-Riley 24 dB/octave low-pass leaves
  // 1 / (1 + 9^4) of it, 76.4 dB less.
  REQUIRE(std::abs(full - rms_db(h, "spk2") - 76.4) < 0.5);
  REQUIRE(std::abs(rms_db(h, "spk0") - full) < 0.1);
}

TEST_CASE("presets, bypass and copy", "[api][frequency]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk1"}})) == "ok");
  const auto presets = h.call("eq.presets")["result"]["presets"];
  REQUIRE(presets.size() == dsp::eq_presets().size());
  REQUIRE(presets[0]["name"] == "flat");
  REQUIRE(presets[0]["bands"].empty());
  for (const auto& p : presets) {
    // What the list shows is what the daemon accepts as bands, and it reads back as that preset.
    REQUIRE(kind(h.call("output.set_eq", {{"id", "spk0"}, {"bands", p["bands"]}})) == "ok");
    REQUIRE(h.call("state.get")["result"]["outputs"]["spk0"]["eq_preset"] == p["name"]);
    auto r = h.call("output.set_eq_preset", {{"id", "spk1"}, {"preset", p["name"]}});
    REQUIRE(r["result"]["eq_preset"] == p["name"]);
    REQUIRE(r["result"]["eq"] == p["bands"]);
    REQUIRE(params(h, "spk1").eq == params(h, "spk0").eq);
  }
  REQUIRE(kind(h.call("output.set_eq", {{"id", "spk0"}, {"bands", kOneBand}})) == "ok");
  REQUIRE(h.call("state.get")["result"]["outputs"]["spk0"]["eq_preset"] == "custom");

  auto r = h.call("output.copy_eq", {{"from", "spk0"}, {"to", "spk1"}});
  REQUIRE(r["result"]["id"] == "spk1");
  REQUIRE(r["result"]["eq"] == h.call("state.get")["result"]["outputs"]["spk0"]["eq"]);
  REQUIRE(params(h, "spk1").eq == params(h, "spk0").eq);

  // Bypass keeps the bands and takes them out of the response.
  r = h.call("output.bypass_eq", {{"id", "spk0"}, {"bypass", true}});
  REQUIRE(r["result"]["eq_bypass"] == true);
  REQUIRE(r["result"]["eq"].size() == 1);
  REQUIRE(params(h, "spk0").eq_bypass);
  const auto flat = h.call("output.response", {{"id", "spk0"}, {"points", 31}})["result"];
  for (const auto& v : flat["db"]) REQUIRE(std::abs(v.get<double>()) < 1e-9);
  REQUIRE(kind(h.call("output.bypass_eq", {{"id", "spk0"}, {"bypass", false}})) == "ok");
  REQUIRE(h.call("state.get")["result"]["outputs"]["spk0"]["eq_bypass"] == false);
}

TEST_CASE("response_02_the_api_curve_is_the_curve_of_the_parameters_in_force", "[api][frequency]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("output.set_eq", {{"id", "spk0"}, {"bands", kOneBand}})) == "ok");
  REQUIRE(kind(h.call("output.set_crossover", {{"id", "spk0"}, {"high_pass_hz", 80}})) == "ok");
  REQUIRE(kind(h.call("group.set_eq", {{"preset", "warm"}})) == "ok");
  const auto r = h.call("output.response", {{"id", "spk0"}, {"points", 31}})["result"];
  const auto hz = r["hz"].get<std::vector<double>>();
  const auto db = r["db"].get<std::vector<double>>();
  REQUIRE(hz == dsp::log_spaced(20.0, 20000.0, 31));
  std::vector<double> want(31);
  dsp::chain_response_db(params(h, "spk0"), 48000.0, hz, want);
  REQUIRE(db == want);
  REQUIRE(db[0] < -40.0);  // the high-pass
  REQUIRE(h.call("output.response", {{"id", "spk0"}})["result"]["hz"].size() == 64);
  REQUIRE(kind(h.call("output.response", {{"id", "spk9"}})) == "not_found");
}

TEST_CASE("the group's equaliser reaches every output, also one that joins later", "[api][frequency]") {
  ApiHarness h;
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}, {"params", {{"frequency", 1000}}}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}})) == "ok");
  h.run(4s);
  const double before = rms_db(h, "spk0");
  Json cut = kOneBand;
  cut[0]["gain_db"] = -12.0;
  auto r = h.call("group.set_eq", {{"bands", cut}});
  REQUIRE(kind(r) == "ok");
  REQUIRE(r["result"] == Json{{"bands", cut}, {"bypass", false}, {"preset", "custom"}});
  REQUIRE(params(h, "spk0").group_eq.bands[0].gain_db == -12.0F);
  REQUIRE_FALSE(params(h, "spk0").eq.bands[0].enabled);  // the output's own equaliser is another thing
  h.run(4s);
  REQUIRE(std::abs(before - rms_db(h, "spk0") - 12.0) < 0.2);

  REQUIRE(kind(h.call("group.add", {{"id", "spk2"}, {"latency_ms", 130}})) == "ok");
  REQUIRE(params(h, "spk2").group_eq == params(h, "spk0").group_eq);
  // A change of one output keeps the group's equaliser on it.
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk2"}, {"gain", 0.5}})) == "ok");
  REQUIRE(params(h, "spk2").group_eq.bands[0].enabled);

  // Bypass alone keeps the bands; it is heard and it is in the state and in telemetry.
  r = h.call("group.set_eq", {{"bypass", true}});
  REQUIRE(r["result"]["bands"] == cut);
  REQUIRE(r["result"]["bypass"] == true);
  REQUIRE(params(h, "spk0").group_eq_bypass);
  REQUIRE(params(h, "spk2").group_eq_bypass);
  h.run(4s);
  REQUIRE(std::abs(before - rms_db(h, "spk0")) < 0.2);
  REQUIRE(h.call("state.get")["result"]["group"]["eq"]["bypass"] == true);
  h.events().clear();
  h.run(300ms);
  bool seen = false;
  for (const auto& e : h.events()) {
    if (e.value("method", "") != "telemetry") continue;
    seen = true;
    REQUIRE(e["params"]["group"]["eq"]["bands"] == cut);
  }
  REQUIRE(seen);
  r = h.call("group.set_eq", {{"preset", "loudness"}, {"bypass", false}});
  REQUIRE(r["result"]["preset"] == "loudness");
  REQUIRE(params(h, "spk0").group_eq == dsp::find_eq_preset("loudness")->settings);
}

TEST_CASE("profiles keep crossover and group equaliser, and older profiles still load", "[api][frequency]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("output.set_role", {{"id", "spk0"}, {"role", "sub"}, {"crossover_hz", 85}})) == "ok");
  REQUIRE(kind(h.call("output.set_crossover", {{"id", "spk0"}, {"slope_db", 48}})) == "ok");
  REQUIRE(kind(h.call("output.bypass_eq", {{"id", "spk0"}, {"bypass", true}})) == "ok");
  REQUIRE(kind(h.call("group.set_eq", {{"preset", "vocal"}, {"bypass", true}})) == "ok");
  const auto saved = params(h, "spk0");
  REQUIRE(kind(h.call("group.save_profile", {{"name", "cinema"}})) == "ok");
  REQUIRE(kind(h.call("group.set_layout", {{"layout", "stereo"}})) == "ok");
  REQUIRE(kind(h.call("group.set_eq", {{"preset", "flat"}})) == "ok");
  REQUIRE(kind(h.call("group.load_profile", {{"name", "cinema"}})) == "ok");
  REQUIRE(params(h, "spk0").crossover == saved.crossover);
  REQUIRE(params(h, "spk0").mix == saved.mix);
  REQUIRE(params(h, "spk0").group_eq == saved.group_eq);
  REQUIRE_FALSE(params(h, "spk0").eq_bypass);  // the bypasses are for the moment, like solo
  REQUIRE_FALSE(params(h, "spk0").group_eq_bypass);

  Json old = h.profiles().profiles["cinema"];
  old["members"][0].erase("crossover");
  old.erase("group_eq");
  h.profiles().profiles["old"] = old;
  REQUIRE(kind(h.call("group.load_profile", {{"name", "old"}})) == "ok");
  REQUIRE(params(h, "spk0").crossover == dsp::CrossoverSettings{});
  REQUIRE(params(h, "spk0").group_eq == dsp::EqSettings{});

  Json bad = h.profiles().profiles["cinema"];
  bad["members"][0]["crossover"]["slope_db"] = 30;
  h.profiles().profiles["bad"] = bad;
  REQUIRE(kind(h.call("group.load_profile", {{"name", "bad"}})) == "corrupt");
  bad = h.profiles().profiles["cinema"];
  bad["group_eq"][0]["q"] = 900;
  h.profiles().profiles["bad"] = bad;
  REQUIRE(kind(h.call("group.load_profile", {{"name", "bad"}})) == "corrupt");
  REQUIRE(params(h, "spk0").group_eq == dsp::EqSettings{});  // a bad profile changes nothing
}

TEST_CASE("surround_02_three_point_oh_through_the_api_puts_a_mono_tone_in_the_centre_only",
          "[api][surround]") {
  ApiHarness h;
  for (const char* id : {"spk0", "spk1", "spk2"})
    REQUIRE(kind(h.call("group.add", {{"id", id}, {"latency_ms", 100}, {"calibrate", false}})) == "ok");
  REQUIRE(kind(h.call("group.set_layout", {{"layout", "5.0"}})) == "invalid_argument");  // three outputs
  const auto r = h.call("group.set_layout", {{"layout", "3.0"}})["result"];
  REQUIRE(r["roles"]["spk0"] == "front_left");
  REQUIRE(r["roles"]["spk2"] == "front_centre");
  REQUIRE(h.call("state.get")["result"]["group"]["layout"] == "3.0");
  // A tone is the same on both sides: the centre plays it, the fronts are left with nothing.
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  h.run(std::chrono::seconds(3));
  const auto peak = [&](const char* id) {
    float m = 0.0F;
    const auto* out = h.provider().last_created(DeviceId{id});
    for (int i = 0; i < 200; ++i) {
      if (const auto s = out->sounding(h.rig().clock().now() - std::chrono::milliseconds(300 + i)))
        m = std::max({m, std::abs((*s)[0]), std::abs((*s)[1])});
    }
    return m;
  };
  INFO(peak("spk0") << " " << peak("spk1") << " " << peak("spk2"));
  REQUIRE(peak("spk2") > 0.1F);
  REQUIRE(peak("spk0") < 0.01F);
  REQUIRE(peak("spk1") < 0.01F);
  // Saved with the member, so it comes back as it was.
  bool saved = false;
  for (const auto& m : h.members().stored)
    saved = saved || (m.value("id", "") == "spk2" && m.value("upmix", "") == "centre");
  REQUIRE(saved);
}

TEST_CASE("surround_03_a_scene_keeps_the_surround_places", "[api][surround]") {
  ApiHarness h;
  for (const char* id : {"spk0", "spk1", "spk2"})
    REQUIRE(kind(h.call("group.add", {{"id", id}, {"latency_ms", 100}, {"calibrate", false}})) == "ok");
  REQUIRE(kind(h.call("group.set_layout", {{"layout", "3.0"}})) == "ok");
  const auto saved = h.call("scene.save", {{"name", "Film"}});
  INFO(saved.dump());
  REQUIRE(kind(saved) == "ok");
  REQUIRE(kind(h.call("group.set_layout", {{"layout", "party"}})) == "ok");
  REQUIRE(kind(h.call("scene.apply", {{"name", "Film"}})) == "ok");
  h.run(std::chrono::seconds(3));
  REQUIRE(h.call("state.get")["result"]["group"]["layout"] == "3.0");
}
