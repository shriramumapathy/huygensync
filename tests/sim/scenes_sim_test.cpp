// Scenes and dynamics through the API: a scene switch crossfades to exactly the stored state without
// ever going over the limiter's ceiling; the sleep timer fades out and stops; scenes run at a time of day.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

#include "huysync/dsp/compressor.hpp"

#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using namespace std::chrono_literals;
using api::Json;

namespace {

void ok(ApiHarness& h, const std::string& method, Json params = Json::object()) {
  const auto r = h.call(method, std::move(params));
  INFO(method << ": " << r.dump());
  REQUIRE(ApiHarness::error_kind(r) == "ok");
}

// What a scene keeps of an output, as state.get shows it: everything but the live and latency members.
Json settings(Json out) {
  for (const char* k : {"state", "latency_ms", "latency_source", "solo"}) out.erase(k);
  return out;
}

double loudest(ApiHarness& h, const std::vector<std::string>& ids, Duration window) {
  double peak = 0.0;
  for (const auto& id : ids) {
    const FakeOutput* f = h.provider().last_created(DeviceId{id});
    const auto frames = static_cast<std::size_t>(to_seconds(window) * f->true_rate()) + 16;
    for (float v : f->played_since(h.rig().clock().now() - window, frames))
      peak = std::max(peak, static_cast<double>(std::abs(v)));
  }
  return peak;
}

void two_outputs(ApiHarness& h) {
  ok(h, "source.select", {{"kind", "tone"}});
  ok(h, "group.add", {{"id", "spk0"}, {"calibrate", false}});
  ok(h, "group.add", {{"id", "spk1"}, {"calibrate", false}});
  h.run(3s);
}

}  // namespace

TEST_CASE("a scene switch reaches the stored state exactly and never exceeds the limiter ceiling",
          "[sim][scenes]") {
  ApiHarness h;
  two_outputs(h);
  // "Quiet": low gains and volume.
  ok(h, "output.set_gain", {{"id", "spk0"}, {"gain", 0.25}});
  ok(h, "output.set_gain", {{"id", "spk1"}, {"gain", 0.25}});
  ok(h, "group.set_volume", {{"gain", 0.5}});
  ok(h, "scene.save", {{"name", "Quiet"}});
  // "Loud": +12 dB on each output (the tone is at -6 dBFS, so the limiter must work), a mono matrix, an
  // equaliser band, a crossover, a gentle compressor and loudness normalisation aimed high, so the
  // signal still reaches the limiter.
  ok(h, "output.set_gain", {{"id", "spk0"}, {"gain", 4.0}});
  ok(h, "output.set_gain", {{"id", "spk1"}, {"gain", 4.0}});
  ok(h, "output.set_matrix", {{"id", "spk1"}, {"ll", 0.5}, {"lr", 0.5}, {"rl", 0.5}, {"rr", 0.5}});
  ok(h, "output.set_eq",
     {{"id", "spk0"},
      {"bands",
       Json::array({Json{{"type", "peaking"}, {"frequency_hz", 1000.0}, {"q", 1.0}, {"gain_db", 6.0}}})}});
  ok(h, "output.set_crossover", {{"id", "spk1"}, {"high_pass_hz", 80.0}});
  ok(h, "group.set_volume", {{"gain", 1.0}});
  ok(h, "group.set_compressor",
     {{"enabled", true}, {"threshold_db", -10.0}, {"ratio", 2.0}, {"knee_db", 0.0}, {"makeup_db", 0.0}});
  ok(h, "source.set_loudness", {{"enabled", true}, {"target_lufs", -5.0}});
  ok(h, "scene.save", {{"name", "Loud"}});
  const Json loud = h.call("state.get")["result"];

  ok(h, "scene.apply", {{"name", "Quiet"}, {"crossfade_ms", 0}});
  h.run(2s);
  const Json quiet = h.call("state.get")["result"];
  REQUIRE(quiet["outputs"]["spk0"]["gain"] == 0.25);
  REQUIRE(quiet["engine"]["volume"] == 0.5);
  REQUIRE(quiet["group"]["scene"]["current"] == "Quiet");

  ok(h, "scene.apply", {{"name", "Loud"}, {"crossfade_ms", 3000}});
  double peak = 0.0;
  bool crossfading_seen = false;
  for (int i = 0; i < 50; ++i) {  // 5 s, through the crossfade and after it
    h.run(100ms);
    peak = std::max(peak, loudest(h, {"spk0", "spk1"}, 100ms));
    if (i == 10) {
      const Json mid = h.call("state.get")["result"];
      crossfading_seen = mid["group"]["scene"]["crossfading"] == true;
      const double g = mid["outputs"]["spk0"]["gain"].get<double>();
      REQUIRE(g > 0.25);  // on the way
      REQUIRE(g < 4.0);
    }
  }
  INFO("loudest sample on the way: " << peak);
  REQUIRE(crossfading_seen);
  REQUIRE(peak > 0.89F);  // past the limiter's threshold: the test exercised it
  REQUIRE(peak <= 1.0);   // and never over full scale, the chain's ceiling
  const Json after = h.call("state.get")["result"];
  for (const char* id : {"spk0", "spk1"}) {
    INFO(id);
    REQUIRE(settings(after["outputs"][id]) == settings(loud["outputs"][id]));
  }
  REQUIRE(after["engine"]["volume"] == loud["engine"]["volume"]);
  REQUIRE(after["group"]["eq"] == loud["group"]["eq"]);
  REQUIRE(after["group"]["compressor"] == loud["group"]["compressor"]);
  REQUIRE(after["source"]["loudness"] == loud["source"]["loudness"]);
  REQUIRE(after["group"]["scene"] == Json{{"current", "Loud"}, {"crossfading", false}});
  REQUIRE(std::any_of(h.events().begin(), h.events().end(), [](const Json& e) {
    return e["params"].value("type", "") == "scene" && e["params"].value("done", false);
  }));
}

TEST_CASE("a scene leaves group members it does not know alone and reports the ones that are missing",
          "[sim][scenes]") {
  ApiHarness h;
  two_outputs(h);
  ok(h, "output.set_gain", {{"id", "spk0"}, {"gain", 0.5}});
  ok(h, "scene.save", {{"name", "One"}});
  ok(h, "group.remove", {{"id", "spk0"}});
  ok(h, "group.add", {{"id", "spk2"}, {"calibrate", false}});
  ok(h, "output.set_gain", {{"id", "spk2"}, {"gain", 0.7}});
  const auto r = h.call("scene.apply", {{"name", "One"}, {"crossfade_ms", 0}})["result"];
  REQUIRE(r["missing"] == Json::array({"spk0"}));
  REQUIRE(h.engine().output(DeviceId{"spk2"})->params.gain == 0.7F);
  REQUIRE_FALSE(h.engine().output(DeviceId{"spk0"}));  // a scene does not change who is in the group
  REQUIRE(ApiHarness::error_kind(h.call("scene.apply", {{"name", "Nope"}})) == "not_found");
}

TEST_CASE("the sleep timer fades the volume out, stops the source and puts the volume back",
          "[sim][scenes]") {
  ApiHarness h;
  two_outputs(h);
  ok(h, "group.set_volume", {{"gain", 0.8}});
  ok(h, "group.sleep", {{"minutes", 1.0}, {"fade_s", 20.0}});
  REQUIRE(h.call("state.get")["result"]["group"]["sleep_minutes"] == 1.0);
  h.run(39s);
  REQUIRE(h.engine().master_gain() == 0.8F);  // the fade has not begun
  h.run(11s);                                 // half way through the fade
  const float mid = h.engine().master_gain();
  REQUIRE(mid < 0.8F * 0.2F);  // even steps in decibels: half way is far down
  REQUIRE(mid > 0.0F);
  h.run(11s);
  REQUIRE(h.engine().status().source_name.empty());
  REQUIRE(h.engine().master_gain() == 0.8F);
  const Json st = h.call("state.get")["result"];
  REQUIRE(st["group"]["sleep_minutes"] == 0.0);
  REQUIRE(st["source"]["kind"] == "");
  REQUIRE(std::any_of(h.events().begin(), h.events().end(),
                      [](const Json& e) { return e["params"].value("type", "") == "sleep"; }));
  // Cancelled during the fade, the volume comes back at once.
  ok(h, "source.select", {{"kind", "tone"}});
  ok(h, "group.sleep", {{"minutes", 0.5}, {"fade_s", 20.0}});
  h.run(20s);
  REQUIRE(h.engine().master_gain() < 0.8F);
  ok(h, "group.sleep", {{"minutes", 0}});
  REQUIRE(h.engine().master_gain() == 0.8F);
  h.run(15s);
  REQUIRE_FALSE(h.engine().status().source_name.empty());
}

TEST_CASE("a scheduled scene is applied when the local time comes", "[sim][scenes]") {
  ApiHarness h;
  // 2026-11-15 06:59:30 UTC, in a zone 5 h 30 min ahead: 12:29:30 local.
  h.wall().set(1'794'725'970);
  h.wall().set_offset(5 * 3600 + 1800);
  two_outputs(h);
  ok(h, "output.set_gain", {{"id", "spk0"}, {"gain", 0.3}});
  ok(h, "scene.save", {{"name", "Lunch"}});
  ok(h, "output.set_gain", {{"id", "spk0"}, {"gain", 1.0}});
  ok(h, "scene.schedule", {{"name", "Lunch"}, {"at", "12:30"}});
  REQUIRE(h.call("scene.list")["result"]["scenes"][0]["at"] == "12:30");
  REQUIRE(ApiHarness::error_kind(h.call("scene.schedule", {{"name", "Lunch"}, {"at", "25:00"}})) ==
          "invalid_argument");
  h.run(1s);
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params.gain == 1.0F);
  h.wall().set(1'794'726'000);  // 12:30:00 local
  h.run(4s);                    // the scheduled crossfade is 3 s
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params.gain == 0.3F);
  // Saving the scene again keeps its time; clearing the time stops it.
  ok(h, "scene.save", {{"name", "Lunch"}});
  REQUIRE(h.scenes().profiles["Lunch"]["at"] == "12:30");
  ok(h, "scene.schedule", {{"name", "Lunch"}, {"at", ""}});
  REQUIRE_FALSE(h.call("scene.list")["result"]["scenes"][0].contains("at"));
}

TEST_CASE("night mode, the compressor and loudness are validated and reach every output", "[sim][scenes]") {
  ApiHarness h;
  two_outputs(h);
  ok(h, "group.night_mode", {{"on", true}});
  REQUIRE(h.engine().output(DeviceId{"spk1"})->params.compressor == dsp::night_mode());
  ok(h, "group.set_compressor", {{"ratio", 8.0}});
  REQUIRE(h.engine().compressor().ratio == 8.0F);
  REQUIRE(h.engine().compressor().threshold_db == dsp::night_mode().threshold_db);  // others unchanged
  REQUIRE(h.call("state.get")["result"]["group"]["night"] == false);
  REQUIRE(ApiHarness::error_kind(h.call("group.set_compressor", {{"ratio", 0.5}})) == "out_of_range");
  ok(h, "group.night_mode", {{"on", false}});
  REQUIRE_FALSE(h.engine().compressor().enabled);
  ok(h, "group.add", {{"id", "spk2"}, {"calibrate", false}});  // a later joiner gets the group's settings
  ok(h, "group.set_compressor", {{"enabled", true}});
  REQUIRE(h.engine().output(DeviceId{"spk2"})->params.compressor.enabled);
  REQUIRE(ApiHarness::error_kind(h.call("source.set_loudness", {{"target_lufs", -60.0}})) == "out_of_range");
  ok(h, "source.set_loudness", {{"enabled", true}});
  h.run(5s);
  const Json t = h.call("engine.status")["result"];
  REQUIRE(t.contains("loudness_lufs"));
  REQUIRE(t["loudness_gain_db"].get<double>() != 0.0);  // the tone is not at the target
}
