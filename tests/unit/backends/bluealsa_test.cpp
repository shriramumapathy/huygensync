#include "bluealsa/bluealsa.hpp"

#include <catch2/catch_test_macros.hpp>

#include "huysync/util/fake_clock.hpp"

#include "fake/fake_provider.hpp"

using namespace huysync;
using namespace huysync::backends::bluealsa;

TEST_CASE("BlueALSA raw PCM config is built from validated input only", "[backends]") {
  const auto c = raw_pcm_config("AA:BB:CC:DD:EE:01");
  REQUIRE(c.has_value());
  REQUIRE(c->find("type bluealsa") != std::string::npos);  // the raw type, not the plug-wrapped PCM
  REQUIRE(c->find("device \"AA:BB:CC:DD:EE:01\"") != std::string::npos);
  REQUIRE(c->find("profile \"a2dp\"") != std::string::npos);
  REQUIRE_FALSE(raw_pcm_config("AA:BB:CC:DD:EE:01\" } pcm.evil {").has_value());
  REQUIRE_FALSE(raw_pcm_config("AA:BB:CC:DD:EE:01", "hfp\"").has_value());
  REQUIRE(raw_pcm_config("AA:BB:CC:DD:EE:01", "sco").has_value());
}

TEST_CASE("BlueALSA device ids round-trip and reject anything else", "[backends]") {
  REQUIRE(make_device_id("AA:BB:CC:DD:EE:01") == "bluealsa:AA:BB:CC:DD:EE:01");
  REQUIRE(address_from_id("bluealsa:AA:BB:CC:DD:EE:01") == "AA:BB:CC:DD:EE:01");
  REQUIRE_FALSE(address_from_id("alsa:hw:CARD=PCH,DEV=0").has_value());
  REQUIRE_FALSE(address_from_id("bluealsa:not-an-address").has_value());
  REQUIRE_FALSE(address_from_id("bluealsa:AA:BB:CC:DD:EE:01\" }").has_value());
}

namespace {
device::BluetoothDevice speaker(const char* address, const char* name) {
  return device::BluetoothDevice{
      DeviceId{address}, name, false, false, false, std::nullopt, std::chrono::milliseconds(150)};
}
// Scan, pair and connect, the way a user would.
void connect(backends::fake::FakeBluetooth& bt, const char* address) {
  for (const auto op : {device::BluetoothOp::kPair, device::BluetoothOp::kConnect}) {
    REQUIRE(bt.request(op, DeviceId{address}, {}).ok());
    bt.run_pending();
  }
}
}  // namespace

TEST_CASE("BlueALSA provider lists exactly the connected speakers and follows changes", "[backends]") {
  util::FakeClock clock;
  backends::fake::FakeBluetooth bt;
  bt.add_nearby(speaker("AA:BB:CC:DD:EE:01", "Kitchen"));
  bt.add_nearby(speaker("AA:BB:CC:DD:EE:02", "Desk"));
  REQUIRE(bt.request(device::BluetoothOp::kScanStart, DeviceId{}, {}).ok());
  bt.run_pending();

  auto provider = make_provider(bt, clock);
  REQUIRE(provider->name() == "bluealsa");
  REQUIRE(provider->enumerate().empty());  // seen, but not connected: not an output

  std::vector<std::pair<device::DeviceChange, std::string>> seen;
  auto sub = provider->on_change(
      [&](device::DeviceChange c, const device::DeviceInfo& info) { seen.emplace_back(c, info.id.str()); });
  connect(bt, "AA:BB:CC:DD:EE:01");
  const auto list = provider->enumerate();
  REQUIRE(list.size() == 1);
  REQUIRE(list[0].id.str() == "bluealsa:AA:BB:CC:DD:EE:01");
  REQUIRE(list[0].kind == device::DeviceKind::kBluetooth);
  REQUIRE(list[0].name == "Kitchen");
  REQUIRE(list[0].reported_latency == Duration(std::chrono::milliseconds(150)));
  REQUIRE(seen.size() == 1);
  REQUIRE(seen[0] == std::pair{device::DeviceChange::kAdded, std::string("bluealsa:AA:BB:CC:DD:EE:01")});

  // A connected keyboard or mouse is not an output, and so is never reconnected by a takeover either.
  auto keyboard = speaker("AA:BB:CC:DD:EE:09", "Keyboard");
  keyboard.audio_sink = false;
  bt.add_nearby(keyboard);
  connect(bt, "AA:BB:CC:DD:EE:09");
  REQUIRE(provider->enumerate().size() == 1);
  REQUIRE(provider->create(DeviceId{"bluealsa:AA:BB:CC:DD:EE:09"}) == nullptr);

  // An output object exists only for a connected speaker with a well-formed id. Nothing is opened here.
  REQUIRE(provider->create(DeviceId{"bluealsa:AA:BB:CC:DD:EE:01"}) != nullptr);
  REQUIRE(provider->create(DeviceId{"bluealsa:AA:BB:CC:DD:EE:02"}) == nullptr);
  REQUIRE(provider->create(DeviceId{"bluealsa:AA:BB:CC:DD:EE:01\" }"}) == nullptr);

  REQUIRE(bt.request(device::BluetoothOp::kDisconnect, DeviceId{"AA:BB:CC:DD:EE:01"}, {}).ok());
  bt.run_pending();
  REQUIRE(provider->enumerate().empty());
  REQUIRE(seen.size() == 2);
  REQUIRE(seen[1].first == device::DeviceChange::kRemoved);

  sub.reset();
  connect(bt, "AA:BB:CC:DD:EE:02");
  REQUIRE(seen.size() == 2);  // unsubscribed
  REQUIRE(provider->enumerate().size() == 1);
}
