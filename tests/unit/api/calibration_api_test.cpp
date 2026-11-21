#include <catch2/catch_test_macros.hpp>

#include "huysync/api/acoustic_calibrator.hpp"

#include "fake/fake_mic.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {

// Installs an AcousticCalibrator whose microphone hears every in-group fake from 2 m, and whose idle
// hook steps the simulation (the job runs inline in deterministic mode).
struct CalibrationSetup {
  std::unique_ptr<api::AcousticCalibrator> calibrator;
  float mic_gain = 1.0F;
  ApiHarness::Configure configure() {
    return [this](ApiHarness& h, api::Services& s) {
      auto mic = [&h, this](std::string_view) -> Result<std::unique_ptr<device::CaptureDevice>> {
        backends::fake::FakeMicConfig cfg;
        cfg.input_gain = mic_gain;
        for (const auto& o : h.engine().outputs()) {
          backends::fake::RoomSource src;
          src.output = h.provider().last_created(o.id);
          src.distance_m = 2.0;
          src.paths.assign(
              1, backends::fake::RoomPath{0ms, 0.5F});  // GCC 13 -Warray-bounds false positive on ={x}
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

}  // namespace

TEST_CASE("calibration through the API measures and applies latencies", "[api][calibration]") {
  CalibrationSetup cal;
  ApiHarness h({}, cal.configure());
  // True latencies of the harness fakes are 50, 90 and 130 ms; tell the engine 100 ms for all.
  for (const char* id : {"spk0", "spk1", "spk2"}) {
    REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", id}, {"latency_ms", 100}})) == "ok");
  }
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "ramp"}})) == "ok");
  h.run(5s);
  const auto start = h.call("calibration.start");
  REQUIRE(ApiHarness::error_kind(start) == "ok");
  const auto job = start["result"]["job"].get<std::uint64_t>();
  h.server().run_pending();  // runs the job (stepping the simulation) and then applies its result
  const auto status = h.call("job.status", {{"job", job}});
  INFO(status.dump());
  REQUIRE(status["result"]["state"] == "done");
  const auto report = h.call("calibration.report")["result"];
  REQUIRE(report["ok"] == true);
  const double l0 = to_ms(h.engine().output(DeviceId{"spk0"})->downstream_latency);
  const double l1 = to_ms(h.engine().output(DeviceId{"spk1"})->downstream_latency);
  const double l2 = to_ms(h.engine().output(DeviceId{"spk2"})->downstream_latency);
  INFO(l0 << " " << l1 << " " << l2);
  REQUIRE(std::abs((l1 - l0) - 40.0) < 0.25);
  REQUIRE(std::abs((l2 - l0) - 40.0 * 2) < 0.25);
  const auto members = h.call("group.list")["result"]["members"];
  REQUIRE(members[0]["latency_source"] == "acoustic");
  REQUIRE(members[0]["latency_confidence"].get<double>() > 0.5);

  // A one-sweep verify reports the remaining error and changes nothing.
  const auto v = h.call("calibration.verify", {{"id", "spk1"}});
  REQUIRE(ApiHarness::error_kind(v) == "ok");
  h.server().run_pending();
  const auto vr = h.call("calibration.report")["result"];
  REQUIRE(vr["kind"] == "verify");
  REQUIRE(std::abs(vr["devices"][0]["error_ms"].get<double>()) < 0.5);
  REQUIRE(to_ms(h.engine().output(DeviceId{"spk1"})->downstream_latency) == l1);
}

TEST_CASE("a failed calibration leaves every estimate in place", "[api][calibration]") {
  CalibrationSetup cal;
  cal.mic_gain = 0.0F;  // the microphone hears nothing
  ApiHarness h({}, cal.configure());
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 100}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk2"}})) == "ok");  // delay report: 130 ms
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  h.run(5s);
  REQUIRE(ApiHarness::error_kind(h.call("calibration.start")) == "ok");
  h.server().run_pending();
  REQUIRE(h.call("calibration.report")["result"]["ok"] == false);
  REQUIRE(h.engine().output(DeviceId{"spk0"})->downstream_latency == 100ms);
  REQUIRE(h.engine().output(DeviceId{"spk2"})->downstream_latency == 130ms);
  const auto members = h.call("group.list")["result"]["members"];
  REQUIRE(members[1]["latency_source"] == "delay_report");
}
