// Speaker health and battery as the API reports them.
#include <catch2/catch_test_macros.hpp>

#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using namespace std::chrono_literals;

TEST_CASE("a Bluetooth output reports its battery and health; device.list shows both", "[api]") {
  ApiHarness h;
  auto c = fake_config("bluealsa:AA:BB:CC:DD:EE:07", 48000, 0.0, 120ms, 7);
  c.info.kind = device::DeviceKind::kBluetooth;
  h.provider().add(c);
  device::BluetoothDevice bt;
  bt.address = DeviceId{"AA:BB:CC:DD:EE:07"};
  bt.name = "Patio";
  bt.paired = true;
  bt.connected = true;
  bt.rssi = -60;
  bt.battery = 35;
  h.bluetooth().add_known(bt);
  REQUIRE(ApiHarness::error_kind(
              h.call("group.add", {{"id", "bluealsa:AA:BB:CC:DD:EE:07"}, {"calibrate", false}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"calibrate", false}})) == "ok");
  h.run(3s);
  const auto members = h.call("group.list")["result"]["members"];
  REQUIRE(members.size() == 2);
  for (const auto& m : members) {
    REQUIRE(m["health"]["rating"] == "good");
    if (m["id"] == "spk0")
      REQUIRE_FALSE(m.contains("battery"));  // not a Bluetooth address
    else
      REQUIRE(m["battery"] == 35);
  }
  const auto list = h.call("device.list")["result"];
  bool found = false;
  for (const auto& d : list["bluetooth"]) {
    if (d["address"] != "AA:BB:CC:DD:EE:07") continue;
    found = true;
    REQUIRE(d["battery"] == 35);
    REQUIRE(d["rssi"] == -60);
    REQUIRE(d["audio_sink"] == true);
  }
  REQUIRE(found);
  for (const auto& d : list["outputs"]) {
    if (d["id"] == "bluealsa:AA:BB:CC:DD:EE:07") {
      REQUIRE(d["battery"] == 35);
      REQUIRE(d["known"] == true);
    }
  }
}

TEST_CASE("an output that drops out is rated poor while it is away", "[api]") {
  ApiHarness h;
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"calibrate", false}})) == "ok");
  h.run(3s);
  h.provider().last_created(DeviceId{"spk0"})->disconnect();
  h.run(2s);
  const auto m = h.call("group.list")["result"]["members"][0];
  REQUIRE(m["state"] == "lost");
  REQUIRE(m["health"]["rating"] == "poor");
}
