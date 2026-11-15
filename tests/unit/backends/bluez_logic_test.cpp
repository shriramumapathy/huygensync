#include "bluez/bluez_logic.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using namespace huysync::backends::bluez;
using namespace std::chrono_literals;

namespace {
// A recorded GetManagedObjects reply (shape of a{oa{sa{sv}}}), trimmed to what matters.
DbusDict recorded() {
  DbusDict objects;
  objects["/org/bluez"] = DbusDict{{"org.bluez.AgentManager1", DbusDict{}}};
  objects["/org/bluez/hci0"] =
      DbusDict{{"org.bluez.Adapter1", DbusDict{{"Address", "00:1A:7D:DA:71:13"}, {"Powered", true}}}};
  objects["/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01"] =
      DbusDict{{"org.bluez.Device1", DbusDict{{"Address", "AA:BB:CC:DD:EE:01"},
                                              {"Alias", "Kitchen JBL"},
                                              {"Paired", true},
                                              {"Trusted", true},
                                              {"Connected", true},
                                              {"RSSI", std::int64_t{-52}},
                                              {"UUIDs", DbusArray{"0000110B-0000-1000-8000-00805F9B34FB",
                                                                  "0000110e-0000-1000-8000-00805f9b34fb"}}}},
               {"org.bluez.MediaControl1", DbusDict{}},
               {"org.bluez.Battery1", DbusDict{{"Percentage", std::uint64_t{80}}}}};
  objects["/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01/fd3"] = DbusDict{
      {"org.bluez.MediaTransport1", DbusDict{{"Device", ObjectPath{"/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01"}},
                                             {"Delay", std::uint64_t{1520}},
                                             {"State", "active"}}}};
  objects["/org/bluez/hci0/dev_AA_BB_CC_DD_EE_02"] = DbusDict{
      {"org.bluez.Device1",
       DbusDict{{"Address", "AA:BB:CC:DD:EE:02"}, {"Name", "Speaker \"two\"\n"}, {"Paired", false}}},
      {"org.bluez.Battery1", DbusDict{{"Percentage", std::uint64_t{250}}}}};  // out of range: ignored
  // Hostile or malformed entries are skipped, not trusted.
  objects["/org/bluez/hci0/dev_bad"] =
      DbusDict{{"org.bluez.Device1", DbusDict{{"Address", "AA:BB; rm -rf /"}}}};
  objects["/org/bluez/hci0/dev_AA_BB_CC_DD_EE_03"] =
      DbusDict{{"org.bluez.Device1", DbusDict{{"Address", "AA:BB:CC:DD:EE:03"},
                                              {"Name", std::string(1000, 'x')},
                                              {"RSSI", std::int64_t{9000}}}}};
  return objects;
}
}  // namespace

TEST_CASE("BlueZ object paths are built only from valid addresses", "[backends]") {
  REQUIRE(device_path("/org/bluez/hci0", "aa:bb:cc:dd:ee:ff") == "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF");
  REQUIRE_FALSE(device_path("/org/bluez/hci0", "AA:BB:CC:DD:EE:F'; ls").has_value());
  REQUIRE_FALSE(device_path("/tmp", "AA:BB:CC:DD:EE:FF").has_value());
  REQUIRE(address_from_path("/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01") == "AA:BB:CC:DD:EE:01");
  REQUIRE_FALSE(address_from_path("/org/bluez/hci0/dev_ZZ").has_value());
}

TEST_CASE("BlueZ managed objects become devices with delay reports", "[backends]") {
  const auto objects = recorded();
  REQUIRE(find_adapter(objects) == "/org/bluez/hci0");
  const auto devs = parse_devices(objects);
  REQUIRE(devs.size() == 3);
  const auto& one = devs[0];
  REQUIRE(one.address == DeviceId{"AA:BB:CC:DD:EE:01"});
  REQUIRE(one.name == "Kitchen JBL");
  REQUIRE(one.paired);
  REQUIRE(one.trusted);
  REQUIRE(one.connected);
  REQUIRE(one.rssi == -52);
  REQUIRE(one.delay_report == 152ms);  // 1520 tenths of a millisecond
  REQUIRE(one.audio_sink);             // advertises A2DP sink
  REQUIRE(one.battery == 80);
  REQUIRE_FALSE(devs[1].battery.has_value());
  REQUIRE_FALSE(devs[2].battery.has_value());
  REQUIRE_FALSE(devs[1].audio_sink);  // no UUIDs: a keyboard or a mouse is never an output
  REQUIRE_FALSE(is_audio_sink_uuid("00001124-0000-1000-8000-00805f9b34fb"));  // HID
  REQUIRE(devs[1].name == "Speaker \"two\"\n");  // kept verbatim; the JSON layer escapes it
  REQUIRE_FALSE(devs[1].delay_report.has_value());
  REQUIRE(devs[2].name.size() == 248);
  REQUIRE_FALSE(devs[2].rssi.has_value());
  REQUIRE(delay_from_dbus(10) == 1ms);
}
