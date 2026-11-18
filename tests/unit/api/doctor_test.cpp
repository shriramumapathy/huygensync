// huysyncctl doctor's diagnosis: every fault seeded into a simulated desktop and group is named, with its
// code, and goes away when the fault does.
#include "huysync/api/doctor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "huysync/ownership/ownership_coordinator.hpp"

#include "fake/fake_takeover.hpp"
#include "support/api_harness.hpp"
#include "support/memory_store.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {

std::vector<std::string> codes(const Json& r) {
  std::vector<std::string> out;
  for (const auto& f : r["findings"]) out.push_back(f["code"].get<std::string>());
  return out;
}

bool named(const std::vector<std::string>& c, const char* code) {
  return std::find(c.begin(), c.end(), code) != c.end();
}

}  // namespace

TEST_CASE("doctor names each seeded fault of a simulated desktop and group", "[api][doctor]") {
  backends::fake::FakeTakeoverPlatform desktop;
  MemoryStore store;
  ownership::OwnershipCoordinator own(desktop, store);
  // The desktop's faults: no Bluetooth audio service, a sound card another program holds, a mixer that
  // cannot be set.
  desktop.state().service_installed = false;
  desktop.state().mixers["1"] = "Master=off";  // card 0 is the busy one; card 1's mixer is the one that fails
  desktop.fail_apply(ownership::ActionKind::kReserveCard, "busy");
  desktop.fail_apply(ownership::ActionKind::kPrepareMixer, "no such control");
  REQUIRE(own.take_over().ok());
  api::Services s;
  s.ownership = &own;
  ApiHarness h(s);

  // The group's: empty, nothing to play.
  auto c = codes(h.call("system.doctor")["result"]);
  INFO(h.call("system.doctor")["result"].dump(2));
  for (const char* code :
       {"ownership.bluetooth_unavailable", "ownership.card_busy", "ownership.mixer_not_set", "group.empty",
        "source.none", "microphone.unavailable"}) {
    INFO(code);
    REQUIRE(named(c, code));
  }
  REQUIRE(h.call("system.doctor")["result"]["ok"] == true);  // warnings, no error

  // An output that is lost, one muted, delays only assumed, the volume at zero.
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"calibrate", false}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}, {"calibrate", false}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  h.run(3s);
  REQUIRE(ApiHarness::error_kind(h.call("output.mute", {{"id", "spk1"}, {"muted", true}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.set_volume", {{"gain", 0.0}})) == "ok");
  h.provider().last_created(DeviceId{"spk0"})->disconnect();
  h.run(2s);
  const Json r = h.call("system.doctor")["result"];
  c = codes(r);
  for (const char* code : {"output.lost", "output.muted", "latency.assumed", "volume.zero"}) {
    INFO(code);
    REQUIRE(named(c, code));
  }
  REQUIRE_FALSE(named(c, "group.empty"));
  REQUIRE_FALSE(named(c, "source.none"));
  REQUIRE(r["ok"] == false);  // a lost output is an error
  for (const auto& f : r["findings"]) {
    REQUIRE_FALSE(f["title"].get<std::string>().empty());
    REQUIRE_FALSE(f["fix"].get<std::string>().empty());
  }

  // Given back, the outputs are with the desktop: that is named too.
  REQUIRE(own.release().ok() == true);
  REQUIRE(named(codes(h.call("system.doctor")["result"]), "ownership.released"));
}

TEST_CASE("doctor's codes for each ownership message and the rest of the facts", "[api][doctor]") {
  using api::ownership_problem_code;
  REQUIRE(ownership_problem_code("sound card 1 was not taken over: busy") == "ownership.card_busy");
  REQUIRE(ownership_problem_code("the mixer of sound card 0 was not set (x)") == "ownership.mixer_not_set");
  REQUIRE(ownership_problem_code("speaker AA:BB:CC:DD:EE:FF did not reconnect (x)") ==
          "ownership.speaker_not_reconnected");
  REQUIRE(ownership_problem_code("Bluetooth speakers were not taken over: x") ==
          "ownership.bluetooth_failed");
  REQUIRE(ownership_problem_code("could not give back sound card 0: x") == "ownership.release_incomplete");
  REQUIRE(ownership_problem_code("could not update the takeover record: x") == "ownership.record_failed");
  REQUIRE(ownership_problem_code("BlueALSA is not installed, so ...") == "ownership.bluetooth_unavailable");

  api::DoctorFacts f;
  f.source = "tone";
  f.source_active = true;
  f.outputs.push_back({"a", "A", "locked", "poor", "acoustic", false});
  f.sync_verdict = "out_of_sync";
  f.skew_ms = 23.0;
  f.waiting = {"b"};
  f.bluetooth = false;
  const auto found = api::diagnose(f);
  std::vector<std::string> c;
  for (const auto& x : found) c.push_back(x.code);
  for (const char* code : {"output.unstable", "sync.out_of_sync", "group.waiting", "bluetooth.unavailable"}) {
    INFO(code);
    REQUIRE(named(c, code));
  }
  REQUIRE_FALSE(named(c, "latency.assumed"));  // measured
  f.group_kind = "earphones";
  f.outputs[0].latency_source = "default";
  const auto ear = api::diagnose(f);
  const auto it =
      std::find_if(ear.begin(), ear.end(), [](const auto& x) { return x.code == "latency.assumed"; });
  REQUIRE(it != ear.end());
  REQUIRE(it->fix.find("tune") != std::string::npos);  // earphones are set by ear, not measured

  api::DoctorFacts healthy;
  healthy.source = "tone";
  healthy.source_active = true;
  healthy.outputs.push_back({"a", "A", "locked", "good", "acoustic", false});
  healthy.sync_verdict = "in_sync";
  REQUIRE(api::diagnose(healthy).empty());
}
