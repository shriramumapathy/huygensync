// Self-healing sync (P23), simulated: music (noise standing in for it) plays at full level while one
// speaker plays a quiet sweep about 24 dB under it; the check must find the speaker's true error, and
// must refuse when the sweep is buried.
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "huysync/api/acoustic_calibrator.hpp"

#include "fake/fake_mic.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {

struct HealSetup {
  std::unique_ptr<api::AcousticCalibrator> calibrator;
  float sweep_path_gain = 0.5F;  // how loud each speaker reaches the microphone
  ApiHarness::Configure configure() {
    return [this](ApiHarness& h, api::Services& s) {
      auto mic = [&h, this](std::string_view) -> Result<std::unique_ptr<device::CaptureDevice>> {
        backends::fake::FakeMicConfig cfg;
        cfg.noise_rms = 1e-3;
        for (const auto& o : h.engine().outputs()) {
          backends::fake::RoomSource src;
          src.output = h.provider().last_created(o.id);
          src.distance_m = 2.0;
          src.paths.assign(1, backends::fake::RoomPath{0ms, sweep_path_gain});
          cfg.sources.push_back(src);
        }
        return std::unique_ptr<device::CaptureDevice>(
            std::make_unique<backends::fake::FakeMic>(cfg, h.rig().clock()));
      };
      calibrator = std::make_unique<api::AcousticCalibrator>(h.engine(), h.rig().clock(), mic,
                                                             engine::CalibrationPlan{},
                                                             [&h](Duration d) { h.rig().run_for(d); });
      s.calibration = calibrator.get();
    };
  }
};

constexpr double kAir = 2.0 / 343.0 * 1000.0;  // ms from 2 m

double latency_ms(ApiHarness& h, const char* id) {
  return to_ms(h.engine().output(DeviceId{id})->downstream_latency);
}

// What the harness made spk0 from, to plug it in again (a reconnect).
FakeOutputConfig spk0_config() {
  auto c = fake_config("spk0", 48000, 0.0, 50ms, 1);
  c.info.kind = device::DeviceKind::kBluetooth;
  return c;
}

std::vector<Json> heal_events(ApiHarness& h) {
  (void)h.call("engine.status");  // collects what the server sent meanwhile
  std::vector<Json> out;
  for (const auto& e : h.events()) {
    if (e.value("method", "") == "event" && e["params"].value("type", "") == "self_heal")
      out.push_back(e["params"]);
  }
  return out;
}

Json check(api::AcousticCalibrator& cal, const char* id) {
  std::atomic<bool> cancelled{false};
  api::JobContext job(1, cancelled, [](double, std::string) {});
  auto r = cal.check(job, DeviceId{id});
  REQUIRE(r.ok());
  return *r;
}

}  // namespace

TEST_CASE("heal_01_a_quiet_sweep_under_music_finds_the_true_error", "[sim][heal]") {
  HealSetup heal;
  ApiHarness h({}, heal.configure());
  // True latencies 50 and 90 ms (plus 5.8 ms of air); the engine is told 52 for spk0. Two speakers play
  // full-scale noise: at the microphone it is about 26 dB above the quiet sweep.
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 52}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 90}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "noise"}})) == "ok");
  h.run(5s);
  const auto r = check(*heal.calibrator, "spk0");
  INFO(r.dump());
  const auto& row = r["devices"][0];
  REQUIRE(row["ok"] == true);
  REQUIRE(row["valid_repeats"] == 2);
  // The distance (2 m, 5.8 ms) is part of the acoustic latency; the engine was told 52 for 50 + 5.8.
  REQUIRE(std::abs(row["error_ms"].get<double>() - (50.0 + 2.0 / 343.0 * 1000.0 - 52.0)) < 0.1);
  REQUIRE(h.engine().output(DeviceId{"spk0"})->downstream_latency == 52ms);  // a check changes nothing
}

TEST_CASE("heal_02_a_reconnect_is_checked_after_it_settles_and_corrected_a_little_at_a_time", "[sim][heal]") {
  HealSetup heal;
  ApiHarness h({}, heal.configure());
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 52}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 90.0 + kAir}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "noise"}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.configure", {{"self_heal", true}})) == "ok");
  h.run(5s);
  REQUIRE(heal_events(h).empty());  // nothing has happened: nothing is checked
  h.provider().add(spk0_config());  // spk0 drops out and comes back
  h.run(19s);
  REQUIRE(heal_events(h).empty());  // still settling
  h.run(15s);
  auto ev = heal_events(h);
  INFO(Json(ev).dump());
  REQUIRE(ev.size() >= 2);
  REQUIRE(ev[0]["listening"] == true);  // the microphone indicator
  REQUIRE(ev[0]["why"] == "reconnected");
  REQUIRE(ev[1]["listening"] == false);
  REQUIRE(ev[1]["corrected_ms"] == 2.0);  // 3.8 ms off: the first step is capped
  REQUIRE(std::abs(latency_ms(h, "spk0") - 54.0) < 1e-6);
  REQUIRE_FALSE(h.call("group.list")["result"]["group"]["self_heal"].contains("listening"));
  // Plugged in again a minute later: checked again (no sooner than two minutes after the last check, see
  // the unit test), once the engine has taken the first correction in; the rest of the error is closed.
  h.run(60s);
  h.provider().add(spk0_config());
  h.run(150s);
  ev = heal_events(h);
  INFO(Json(ev).dump());
  REQUIRE(ev.size() == 4);
  REQUIRE(std::abs(ev[3]["error_ms"].get<double>() - (50.0 + kAir - 54.0)) < 0.2);
  REQUIRE(std::abs(latency_ms(h, "spk0") - (50.0 + kAir)) < 0.2);   // closed over two checks
  REQUIRE(std::abs(latency_ms(h, "spk1") - (90.0 + kAir)) < 1e-6);  // never checked, never moved
}

TEST_CASE("heal_03_a_buried_or_in_time_check_changes_nothing", "[sim][heal]") {
  HealSetup heal;
  ApiHarness h({}, heal.configure());
  // Three speakers at full scale: about 27.5 dB of music over the sweep, past what a check can lift out.
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 52}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 90}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk2"}, {"latency_ms", 130}})) == "ok");
  REQUIRE(ApiHarness::error_kind(
              h.call("source.select", {{"kind", "noise"}, {"params", {{"amplitude", 1.0}}}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.configure", {{"self_heal", true}})) == "ok");
  h.run(5s);
  h.provider().add(spk0_config());
  h.run(40s);
  const auto ev = heal_events(h);
  INFO(Json(ev).dump());
  REQUIRE(ev.size() == 2);
  REQUIRE_FALSE(ev[1].contains("corrected_ms"));
  REQUIRE(latency_ms(h, "spk0") == 52.0);  // never corrected on a reading it cannot trust
}

TEST_CASE("heal_04_off_by_default_nothing_listens", "[sim][heal]") {
  HealSetup heal;
  ApiHarness h({}, heal.configure());
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 52}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 90}})) == "ok");
  REQUIRE(h.call("group.list")["result"]["group"]["self_heal"]["enabled"] == false);
  h.provider().add(spk0_config());
  h.run(40s);
  REQUIRE(heal_events(h).empty());
}
