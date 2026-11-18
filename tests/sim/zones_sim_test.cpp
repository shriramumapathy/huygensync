// Zones: several groups, each with its own outputs and source, in one daemon. Each holds its own skew
// target; an output belongs to one zone at a time; a client hears the zones it talks to.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "huysync/api/group_sync.hpp"

#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {

std::string kind(const Json& r) { return ApiHarness::error_kind(r); }

FakeOutputConfig extra(const std::string& id, double ppm, Duration latency, std::uint32_t seed) {
  auto c = fake_config(id, 48000, ppm, latency, seed);
  c.info.kind = device::DeviceKind::kBluetooth;
  return c;
}

SkewStats watch(ApiHarness& h, Duration d, const std::vector<std::string>& ids) {
  SkewStats s;
  h.rig().run_for(d, [&] {
    h.server().run_pending();
    std::vector<FakeOutput*> fakes;
    for (const auto& id : ids) fakes.push_back(h.provider().last_created(DeviceId{id}));
    s.add(SimRig::skew_ms(fakes, h.rig().clock().now() - 2ms));
  });
  h.run(0ms);
  return s;
}

}  // namespace

TEST_CASE("two zones hold their skew targets independently", "[sim][zones]") {
  ApiHarness h;
  h.provider().add(extra("spk3", -15.0, 70ms, 4));
  REQUIRE(kind(h.call("zone.create", {{"name", "kitchen"}})) == "ok");
  REQUIRE(h.zones().names == std::vector<std::string>{"kitchen"});
  // Main: spk0 and spk1. Kitchen: spk2 and spk3. Each plays its own ramp.
  REQUIRE(kind(h.call("source.select", {{"kind", "ramp"}})) == "ok");
  for (const char* id : {"spk0", "spk1"}) {
    const double lat = id == std::string("spk0") ? 50 : 90;
    REQUIRE(kind(h.call("group.add", {{"id", id}, {"latency_ms", lat}, {"calibrate", false}})) == "ok");
  }
  REQUIRE(kind(h.call_in("kitchen", "source.select", {{"kind", "ramp"}})) == "ok");
  REQUIRE(kind(h.call_in("kitchen", "group.add",
                         {{"id", "spk2"}, {"latency_ms", 130}, {"calibrate", false}})) == "ok");
  REQUIRE(kind(h.call_in("kitchen", "group.add",
                         {{"id", "spk3"}, {"latency_ms", 70}, {"calibrate", false}})) == "ok");
  h.run(5s);
  const auto main_skew = watch(h, 5s, {"spk0", "spk1"});
  // (watch() steps both zones; measure kitchen over the next stretch.)
  const auto kitchen_skew = watch(h, 5s, {"spk2", "spk3"});
  INFO("main " << main_skew.worst << " ms, kitchen " << kitchen_skew.worst << " ms");
  REQUIRE(main_skew.samples > 4000);
  REQUIRE(kitchen_skew.samples > 4000);
  REQUIRE(main_skew.worst <= api::kSkewTargetMs);
  REQUIRE(kitchen_skew.worst <= api::kSkewTargetMs);

  // Each zone is its own group: its members, its latency, its volume.
  const Json zones = h.call("zone.list")["result"]["zones"];
  REQUIRE(zones.size() == 2);
  const Json main_state = h.call("state.get")["result"];
  const Json kitchen_state = h.call_in("kitchen", "state.get")["result"];
  REQUIRE(main_state["group"]["members"] == Json::array({"spk0", "spk1"}));
  REQUIRE(kitchen_state["group"]["members"] == Json::array({"spk2", "spk3"}));
  REQUIRE(kind(h.call_in("kitchen", "group.set_volume", {{"gain", 0.25}})) == "ok");
  REQUIRE(h.call("state.get")["result"]["engine"]["volume"] == 1.0);
  REQUIRE(kind(h.call("engine.set_latency_mode", {{"mode", "safe"}})) == "ok");
  REQUIRE(h.call("state.get")["result"]["engine"]["latency_mode"] == "safe");
  REQUIRE(h.call_in("kitchen", "state.get")["result"]["engine"]["latency_mode"] == "balanced");
  // A latency change in main does not disturb the kitchen. (Its volume back at 1 first: the skew is
  // read from the ramp's amplitude.)
  REQUIRE(kind(h.call_in("kitchen", "group.set_volume", {{"gain", 1.0}})) == "ok");
  h.run(200ms);
  const auto after = watch(h, 3s, {"spk2", "spk3"});
  REQUIRE(after.worst <= api::kSkewTargetMs);
}

TEST_CASE("an output plays in one zone at a time", "[sim][zones]") {
  ApiHarness h;
  REQUIRE(kind(h.call("zone.create", {{"name", "patio"}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"calibrate", false}})) == "ok");
  const Json taken = h.call_in("patio", "group.add", {{"id", "spk0"}, {"calibrate", false}});
  REQUIRE(kind(taken) == "already_exists");
  REQUIRE(taken["error"]["message"].get<std::string>().find("\"main\"") != std::string::npos);
  const Json list = h.call_in("patio", "device.list")["result"]["outputs"];
  const auto spk0 = std::find_if(list.begin(), list.end(), [](const Json& d) { return d["id"] == "spk0"; });
  REQUIRE((*spk0)["zone"] == "main");
  // Removing the zone frees what it held.
  REQUIRE(kind(h.call_in("patio", "group.add", {{"id", "spk1"}, {"calibrate", false}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk1"}, {"calibrate", false}})) == "already_exists");
  REQUIRE(kind(h.call_in("patio", "zone.remove", {{"name", "patio"}})) == "invalid_argument");  // not itself
  REQUIRE(kind(h.call("zone.remove", {{"name", "main"}})) == "invalid_argument");
  REQUIRE(kind(h.call("zone.remove", {{"name", "patio"}})) == "ok");
  REQUIRE(h.zones().names.empty());
  REQUIRE(kind(h.call("group.add", {{"id", "spk1"}, {"calibrate", false}})) == "ok");
  REQUIRE(kind(h.call_in("patio", "state.get")) == "not_found");  // gone
}

TEST_CASE("a client hears the zones it talks to, and zones come back after a restart", "[sim][zones]") {
  ApiHarness h;
  REQUIRE(kind(h.call("zone.create", {{"name", "den"}})) == "ok");
  REQUIRE(kind(h.call("zone.create", {{"name", "Den!"}})) == "invalid_argument");
  REQUIRE(kind(h.call("zone.create", {{"name", "den"}})) == "already_exists");
  h.events().clear();
  // Something happens in the den: this client has not talked to the den, so it hears nothing of it.
  REQUIRE(kind(h.call("group.set_volume", {{"gain", 0.5}})) == "ok");  // main: heard
  const auto heard = [&](const std::string& zone) {
    return std::count_if(h.events().begin(), h.events().end(), [&](const Json& e) {
      return e.value("method", "") == "event" && e["params"].value("zone", "") == zone;
    });
  };
  REQUIRE(heard("main") > 0);
  // The client's den request is its first contact: from then on it hears the den.
  REQUIRE(kind(h.call_in("den", "group.set_volume", {{"gain", 0.3}})) == "ok");
  h.run(200ms);
  REQUIRE(kind(h.call_in("den", "group.set_volume", {{"gain", 0.4}})) == "ok");
  h.run(200ms);
  REQUIRE(heard("den") > 0);

  // A daemon started with the stored zones has them again.
  api::Services s;
  MemoryZones stored;
  stored.names = {"den", "Bad Name", "main"};
  s.zones = &stored;
  ApiHarness again(s);
  const Json z = again.call("zone.list")["result"]["zones"];
  REQUIRE(z.size() == 2);  // main and den; the invalid name and a second "main" are skipped
  REQUIRE(kind(again.call_in("den", "state.get")) == "ok");
}
