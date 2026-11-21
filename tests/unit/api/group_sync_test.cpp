#include "huysync/api/group_sync.hpp"

#include <catch2/catch_test_macros.hpp>

#include <limits>

#include "huysync/api/acoustic_calibrator.hpp"

#include "fake/fake_mic.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using api::MemberSync;
using api::SyncBasis;
using api::SyncVerdict;
using namespace std::chrono_literals;

namespace {

// A calibrator whose microphone hears every in-group fake from 2 m (as in calibration_api_test).
struct Room {
  std::unique_ptr<api::AcousticCalibrator> calibrator;
  ApiHarness::Configure configure() {
    return [this](ApiHarness& h, api::Services& s) {
      auto mic = [&h](std::string_view) -> Result<std::unique_ptr<device::CaptureDevice>> {
        backends::fake::FakeMicConfig cfg;
        for (const auto& o : h.engine().outputs()) {
          backends::fake::RoomSource src;
          src.output = h.provider().last_created(o.id);
          src.distance_m = 2.0;
          src.paths.assign(1, backends::fake::RoomPath{0ms, 0.5F});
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

Json sync_of(ApiHarness& h) { return h.call("group.list")["result"]["group"]["sync"]; }

}  // namespace

TEST_CASE("sync_01_the_skew_is_the_spread_of_the_playing_outputs", "[api][sync]") {
  REQUIRE(api::sync_level({}).verdict == SyncVerdict::kIdle);
  const auto tight = api::sync_level({{true, -1.5, SyncBasis::kMeasured},
                                      {true, 2.0, SyncBasis::kMeasured},
                                      {true, 0.0, SyncBasis::kMeasured}});
  REQUIRE(tight.skew_ms == 3.5);
  REQUIRE(tight.verdict == SyncVerdict::kInSync);
  REQUIRE(tight.playing == 3);
  REQUIRE(tight.basis == SyncBasis::kMeasured);
  // The owner's target: 5 ms is tight, 10 ms is the limit.
  REQUIRE(api::sync_level({{true, 0.0, {}}, {true, 5.0, {}}}).verdict == SyncVerdict::kInSync);
  REQUIRE(api::sync_level({{true, 0.0, {}}, {true, 5.1, {}}}).verdict == SyncVerdict::kAcceptable);
  REQUIRE(api::sync_level({{true, -5.0, {}}, {true, 5.0, {}}}).verdict == SyncVerdict::kAcceptable);
  REQUIRE(api::sync_level({{true, -5.0, {}}, {true, 5.1, {}}}).verdict == SyncVerdict::kOutOfSync);
  REQUIRE(api::sync_level({{true, 0.0, {}}, {true, std::numeric_limits<double>::quiet_NaN(), {}}}).verdict ==
          SyncVerdict::kOutOfSync);
}

TEST_CASE("sync_02_an_output_that_is_not_playing_is_not_counted_and_the_group_is_settling", "[api][sync]") {
  const auto level = api::sync_level({{true, 0.0, SyncBasis::kMeasured},
                                      {true, 1.0, SyncBasis::kMeasured},
                                      {false, 400.0, SyncBasis::kAssumed}});
  REQUIRE(level.verdict == SyncVerdict::kSettling);
  REQUIRE(level.skew_ms == 1.0);
  REQUIRE(level.playing == 2);
  REQUIRE(level.members == 3);
  REQUIRE(level.basis == SyncBasis::kMeasured);
  REQUIRE(api::sync_level({{false, 0.0, {}}}).verdict == SyncVerdict::kSettling);
}

TEST_CASE("sync_03_the_basis_is_the_weakest_latency_among_the_playing_outputs", "[api][sync]") {
  REQUIRE(api::basis_from_latency_source("acoustic") == SyncBasis::kMeasured);
  REQUIRE(api::basis_from_latency_source("cached") == SyncBasis::kMeasured);
  REQUIRE(api::basis_from_latency_source("delay_report") == SyncBasis::kReported);
  REQUIRE(api::basis_from_latency_source("database") == SyncBasis::kAssumed);
  REQUIRE(api::basis_from_latency_source("default") == SyncBasis::kAssumed);
  REQUIRE(api::sync_level({{true, 0.0, SyncBasis::kMeasured}, {true, 0.0, SyncBasis::kReported}}).basis ==
          SyncBasis::kReported);
  REQUIRE(api::sync_level({{true, 0.0, SyncBasis::kAssumed}, {true, 0.0, SyncBasis::kMeasured}}).basis ==
          SyncBasis::kAssumed);
}

TEST_CASE("sync_04_status_group_list_and_telemetry_report_the_group_sync_level", "[api][sync]") {
  ApiHarness h;
  REQUIRE(h.call("engine.status")["result"]["group"]["sync"]["verdict"] == "idle");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk2"}})) == "ok");  // delay report
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  REQUIRE(sync_of(h)["verdict"] == "settling");
  h.run(20s);
  const auto s = sync_of(h);
  INFO(s.dump());
  REQUIRE(s["verdict"] == "in_sync");
  REQUIRE(s["skew_ms"].get<double>() < api::kSkewTightMs);
  REQUIRE(s["playing"] == 2);
  REQUIRE(s["basis"] == "reported");  // one entered by hand, one reported: the weaker one
  REQUIRE(s["target_ms"] == 10.0);
  REQUIRE(h.call("engine.status")["result"]["group"]["sync"]["verdict"] == "in_sync");
  // An output with neither a measurement nor a report makes the figure an assumption.
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}})) == "ok");
  h.run(20s);
  REQUIRE(sync_of(h)["basis"] == "assumed");
}

TEST_CASE("group_01_adding_an_unmeasured_output_measures_the_group", "[api][calibration]") {
  Room room;
  ApiHarness h({}, room.configure());
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "ramp"}})) == "ok");
  // Both requests arrive before the run starts: one run covers both outputs. (call() also runs the job,
  // which steps the simulation, and applies its result.)
  REQUIRE(h.call("group.add", {{"id", "spk0"}})["result"]["calibration"]["skipped"] ==
          "a single output has nothing to be in sync with");
  const int first_id = h.post("group.add", {{"id", "spk1"}});
  const auto second = h.call("group.add", {{"id", "spk2"}})["result"];
  Json first;
  for (const auto& e : h.events())
    if (e.contains("id") && e["id"] == first_id) first = e["result"];
  REQUIRE(first["calibration"].contains("job"));
  REQUIRE(second["calibration"]["job"] == first["calibration"]["job"]);
  const auto status = h.call("job.status", {{"job", first["calibration"]["job"]}})["result"];
  INFO(status.dump());
  REQUIRE(status["state"] == "done");
  REQUIRE(status["result"]["ok"] == true);
  // True latencies of the harness fakes are 50, 90 and 130 ms.
  const double l0 = to_ms(h.engine().output(DeviceId{"spk0"})->downstream_latency);
  const double l1 = to_ms(h.engine().output(DeviceId{"spk1"})->downstream_latency);
  INFO(l0 << " " << l1);
  const double l2 = to_ms(h.engine().output(DeviceId{"spk2"})->downstream_latency);
  REQUIRE(std::abs((l1 - l0) - 40.0) < 0.25);
  REQUIRE(std::abs((l2 - l0) - 80.0) < 0.25);
  h.run(20s);
  const auto s = sync_of(h);
  INFO(s.dump());
  REQUIRE(s["basis"] == "measured");
  REQUIRE(s["verdict"] == "in_sync");
  // A measured output joining again (after a remove) does not start another run.
  REQUIRE(ApiHarness::error_kind(h.call("group.remove", {{"id", "spk1"}})) == "ok");
  REQUIRE(h.call("group.add", {{"id", "spk1"}})["result"]["calibration"].contains("skipped"));
}

TEST_CASE("group_02_no_measurement_when_it_is_not_wanted_or_cannot_help", "[api][calibration]") {
  Room room;
  ApiHarness h({}, room.configure());
  auto skipped = [&](Json params) {
    const auto r = h.call("group.add", std::move(params))["result"];
    REQUIRE_FALSE(r["calibration"].contains("job"));
    return r["calibration"]["skipped"].get<std::string>();
  };
  REQUIRE(skipped({{"id", "spk0"}, {"latency_ms", 100}}) == "a latency was given");
  REQUIRE(skipped({{"id", "spk1"}, {"calibrate", false}}) == "not asked for");
  REQUIRE(h.call("group.configure", {{"auto_calibrate", false}})["result"]["auto_calibrate"] == false);
  REQUIRE(skipped({{"id", "spk2"}}) == "automatic calibration is off");
  REQUIRE(h.call("group.configure", {{"auto_calibrate", true}})["result"]["auto_calibrate"] == true);
  REQUIRE(h.server().run_pending() == 0);

  ApiHarness bare;  // no calibration service
  REQUIRE(bare.call("group.add", {{"id", "spk0"}})["result"]["calibration"]["skipped"] ==
          "calibration is not available");
}

TEST_CASE("group_03_an_earphones_group_is_never_measured_with_test_sweeps", "[api][calibration]") {
  Room room;
  ApiHarness h({}, room.configure());
  const auto g = h.call("group.configure", {{"kind", "earphones"}})["result"];
  REQUIRE(g["kind"] == "earphones");
  const auto r = h.call("group.add", {{"id", "spk2"}})["result"];
  REQUIRE(r["calibration"]["skipped"] == "an earphones group is not measured with the microphone");
  REQUIRE(r["latency_source"] == "delay_report");  // what the earphones report is what is used
  REQUIRE(h.call("engine.status")["result"]["group"]["kind"] == "earphones");
  // Asking for a measurement by hand is still allowed.
  REQUIRE(ApiHarness::error_kind(h.call("calibration.start")) == "ok");
}
