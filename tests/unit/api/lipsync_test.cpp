// Lip-sync: what players are told (the HuygenSync sink's latency, the add-ons' file) is the group latency
// plus the ingest lead, follows every change, and is not repeated when nothing changed.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

#include "huysync/calibration/av_sync.hpp"

#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {

class FakeSink final : public source::LatencyReporter {
 public:
  void report(Duration d) override { told.push_back(d); }
  std::vector<Duration> told;
};

Duration expected(ApiHarness& h) {
  return h.engine().status().group_latency + h.engine().config().ingest_lead;
}

}  // namespace

TEST_CASE("the sink's latency equals the group latency and follows it", "[api][lipsync]") {
  FakeSink sink;
  api::Services s;
  s.latency_reporters.push_back(&sink);
  ApiHarness h(s);
  REQUIRE(ApiHarness::error_kind(
              h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}, {"calibrate", false}})) == "ok");
  h.run(1s);
  REQUIRE_FALSE(sink.told.empty());
  REQUIRE(sink.told.back() == expected(h));
  const auto st = h.call("state.get")["result"];
  REQUIRE(st["engine"]["lipsync_ms"] == to_ms(expected(h)));

  // A slower speaker joins: the group latency grows, and players are told.
  const Duration before = sink.told.back();
  const std::size_t reports = sink.told.size();
  h.run(2s);
  REQUIRE(sink.told.size() == reports);  // nothing changed: nothing said again
  REQUIRE(ApiHarness::error_kind(
              h.call("group.add", {{"id", "spk2"}, {"latency_ms", 300}, {"calibrate", false}})) == "ok");
  h.run(500ms);
  REQUIRE(sink.told.back() == expected(h));
  REQUIRE(sink.told.back() - before == 250ms);

  // The latency mode changes the headroom: told again.
  REQUIRE(ApiHarness::error_kind(h.call("engine.set_latency_mode", {{"mode", "safe"}})) == "ok");
  h.run(500ms);
  REQUIRE(sink.told.back() == expected(h));
  REQUIRE(sink.told.back() > before + 250ms);

  // The slow one leaves: back down.
  REQUIRE(ApiHarness::error_kind(h.call("group.remove", {{"id", "spk2"}})) == "ok");
  h.run(500ms);
  REQUIRE(sink.told.back() == expected(h));
  REQUIRE(h.call("state.get")["result"]["engine"]["lipsync_ms"] == to_ms(sink.told.back()));
}

TEST_CASE("a mix gain is refused when no mix plays", "[api][mix]") {
  ApiHarness h;
  REQUIRE(ApiHarness::error_kind(h.call("source.set_mix_gain", {{"index", 0}, {"gain", 0.5}})) ==
          "not_found");
  REQUIRE(ApiHarness::error_kind(h.call("source.set_mix_gain", {{"index", 9}, {"gain", 0.5}})) ==
          "out_of_range");
  REQUIRE(h.call("state.get")["result"]["source"]["mix"] == Json::array());
}

namespace {
// A phone's film of the test page at 60 fps and its recording, with the sound `late_ms` after each flash.
Json check_params(double late_ms) {
  Json video = Json::array();
  Json audio = Json::array();
  const auto flash_at = [](int k) { return 1000.0 + calibration::flash_schedule(k); };
  for (double t = 0; t < 1000.0 + calibration::flash_schedule(13) + 500.0; t += 1000.0 / 60.0) {
    double lit = 0;
    for (int k = 0; k < 13; ++k) {
      const double s = flash_at(k);
      lit += std::max(0.0, std::min(t + 4.0, s + 100.0) - std::max(t - 4.0, s)) / 8.0;
    }
    video.push_back(Json::array({t, 20.0 + 180.0 * lit}));
  }
  const double end = 1000.0 + calibration::flash_schedule(13) + 500.0;
  for (double t = 0; t < end; t += 2.0) {
    double v = 0.01;
    for (int k = 0; k < 13; ++k) {
      const double c = flash_at(k) + late_ms;
      if (t >= c && t < c + 40.0) v = 0.8;
    }
    audio.push_back(v);
  }
  return Json{{"video", video}, {"audio_t0_ms", 0.0}, {"audio_step_ms", 2.0}, {"audio", audio}};
}
}  // namespace

TEST_CASE("a lip-sync check finds how late the sound is, and its trim reaches the players",
          "[api][lipsync]") {
  FakeSink sink;
  api::Services s;
  s.latency_reporters.push_back(&sink);
  ApiHarness h(s);
  REQUIRE(ApiHarness::error_kind(
              h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}, {"calibrate", false}})) == "ok");
  h.run(1s);
  const auto r = h.call("lipsync.check", check_params(40.0))["result"];
  INFO(r.dump());
  REQUIRE(r["ok"] == true);
  REQUIRE(r["events"] == 13);
  REQUIRE(std::abs(r["offset_ms"].get<double>() - 40.0) < 3.0);
  REQUIRE(std::abs(r["fps"].get<double>() - 60.0) < 0.5);
  const double trim = r["trim_ms"].get<double>();
  REQUIRE(std::abs(trim - 40.0) < 3.0);
  // A check changes nothing; setting the trim does, and players are told the figure with it.
  REQUIRE(h.call("state.get")["result"]["engine"]["lipsync_trim_ms"] == 0.0);
  REQUIRE(ApiHarness::error_kind(h.call("lipsync.set_trim", {{"trim_ms", trim}})) == "ok");
  REQUIRE(std::chrono::abs(sink.told.back() - (expected(h) + from_ms(trim))) < 1us);
  const auto st = h.call("state.get")["result"]["engine"];
  REQUIRE(std::abs(st["lipsync_trim_ms"].get<double>() - trim) < 1e-5);  // kept in nanoseconds
  REQUIRE(std::abs(st["lipsync_ms"].get<double>() - (to_ms(expected(h)) + trim)) < 1e-6);
  // Out of range, or not a film: refused.
  REQUIRE(ApiHarness::error_kind(h.call("lipsync.set_trim", {{"trim_ms", 900}})) != "ok");
  auto bad = check_params(40.0);
  bad["video"] = Json::array({Json::array({10.0, 5.0}), Json::array({5.0, 5.0})});  // out of order
  REQUIRE(ApiHarness::error_kind(h.call("lipsync.check", bad)) != "ok");
  const auto nothing = h.call("lipsync.check", check_params(900.0))["result"];  // no click near any flash
  REQUIRE(nothing["ok"] == false);
}
