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

namespace {
// A recorded org.bluealsa.Manager1.GetPCMs reply (a{oa{sv}}), trimmed: one speaker's playback PCM, its
// microphone PCM (HFP), and entries that must be ignored.
DbusDict recorded_pcms() {
  DbusDict pcms;
  pcms["/org/bluealsa/hci0/dev_AA_BB_CC_DD_EE_01/a2dpsrc/sink"] =
      DbusDict{{"Device", ObjectPath{"/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01"}},
               {"Transport", "A2DP-source"},
               {"Mode", "sink"},
               {"Codec", "AAC"},
               {"Delay", std::uint64_t{1520}}};
  pcms["/org/bluealsa/hci0/dev_AA_BB_CC_DD_EE_01/hfpag/source"] =
      DbusDict{{"Device", ObjectPath{"/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01"}},
               {"Transport", "HFP-AG"},
               {"Mode", "source"},
               {"Codec", "mSBC"}};
  pcms["/org/bluealsa/hci0/dev_bad/a2dpsrc/sink"] = DbusDict{
      {"Device", ObjectPath{"/org/bluez/hci0/dev_bad"}}, {"Transport", "A2DP-source"}, {"Mode", "sink"}};
  pcms["/org/bluealsa/hci0/dev_AA_BB_CC_DD_EE_04/a2dpsrc/sink"] =
      DbusDict{{"Transport", "A2DP-source"}, {"Mode", "sink"}};  // no Device: whose is it?
  return pcms;
}
}  // namespace

TEST_CASE("BlueALSA's playback PCMs are found per speaker; microphones and malformed entries are not",
          "[backends]") {
  const auto pcms = parse_bluealsa_pcms(recorded_pcms());
  REQUIRE(pcms.size() == 1);
  REQUIRE(pcms.at("AA:BB:CC:DD:EE:01").path == "/org/bluealsa/hci0/dev_AA_BB_CC_DD_EE_01/a2dpsrc/sink");
  REQUIRE(pcms.at("AA:BB:CC:DD:EE:01").codec == "AAC");
}

TEST_CASE("bluealsa_4_pcms_are_listed_through_the_object_manager", "[backends]") {
  // GetManagedObjects as BlueALSA v4.3.1 answers it (seen 2026-11-24; it has no GetPCMs any more): the
  // manager object, and each PCM with its properties under org.bluealsa.PCM1.
  DbusDict objects;
  objects["/org/bluealsa"] = DbusDict{{"org.bluealsa.Manager1", DbusDict{{"Version", "v4.3.1"}}}};
  for (const auto& [path, pcm] : recorded_pcms()) {
    objects[path] = DbusDict{{"org.bluealsa.PCM1", pcm}, {"org.freedesktop.DBus.Properties", DbusDict{}}};
  }
  objects["/org/bluealsa/hci0/dev_F8_BA_98_15_B9_C5/a2dpsrc/sink"] =
      DbusDict{{"org.bluealsa.PCM1", DbusDict{{"Device", ObjectPath{"/org/bluez/hci0/dev_F8_BA_98_15_B9_C5"}},
                                              {"Transport", "A2DP-source"},
                                              {"Mode", "sink"},
                                              {"Codec", "SBC"},
                                              {"Delay", std::uint64_t{2930}}}}};
  const auto pcms = parse_bluealsa_objects(objects);
  REQUIRE(pcms.size() == 2);
  REQUIRE(pcms.at("AA:BB:CC:DD:EE:01").codec == "AAC");
  REQUIRE(pcms.at("F8:BA:98:15:B9:C5").codec == "SBC");
  REQUIRE(pcms.at("F8:BA:98:15:B9:C5").path == "/org/bluealsa/hci0/dev_F8_BA_98_15_B9_C5/a2dpsrc/sink");
  REQUIRE(parse_bluealsa_objects(DbusDict{{"/x", std::int64_t{1}}}).empty());
}

TEST_CASE("battery_01_a_speakers_charge_over_its_hands_free_link_fills_in_for_bluez", "[backends]") {
  // GetManagedObjects from BlueALSA with its hands-free profile: one RFCOMM object per speaker.
  DbusDict objects;
  objects["/org/bluealsa/hci0/dev_F8_BA_98_15_B9_C5/rfcomm"] =
      DbusDict{{"org.bluealsa.RFCOMM1", DbusDict{{"Transport", "HFP-AG"}, {"Battery", std::uint64_t{70}}}}};
  objects["/org/bluealsa/hci0/dev_AA_BB_CC_DD_EE_02/rfcomm"] =
      DbusDict{{"org.bluealsa.RFCOMM1", DbusDict{{"Transport", "HFP-AG"}, {"Battery", std::int64_t{-1}}}}};
  objects["/org/bluealsa/hci0/dev_AA_BB_CC_DD_EE_03/rfcomm"] =
      DbusDict{{"org.bluealsa.RFCOMM1", DbusDict{{"Battery", std::uint64_t{200}}}}};
  objects["/org/bluealsa/hci0/dev_bad/rfcomm"] =
      DbusDict{{"org.bluealsa.RFCOMM1", DbusDict{{"Battery", std::uint64_t{50}}}}};
  const auto b = parse_bluealsa_batteries(objects);
  REQUIRE(b.size() == 1);  // unknown (-1), out of range and malformed paths are left out
  REQUIRE(b.at("F8:BA:98:15:B9:C5") == 70);

  // It fills in only where BlueZ has no figure of its own.
  std::vector<device::BluetoothDevice> devs(2);
  devs[0].address = DeviceId{"F8:BA:98:15:B9:C5"};
  devs[1].address = DeviceId{"AA:BB:CC:DD:EE:01"};
  devs[1].battery = 40;
  apply_batteries(devs, {{"F8:BA:98:15:B9:C5", 70}, {"AA:BB:CC:DD:EE:01", 90}});
  REQUIRE(devs[0].battery == std::optional<std::uint8_t>(70));
  REQUIRE(devs[1].battery == std::optional<std::uint8_t>(40));
}

TEST_CASE("BlueALSA's codec list is read in each shape it has had", "[backends]") {
  // BlueALSA 4: a{sa{sv}} keyed by name.
  const DbusValue dict = DbusDict{{"SBC", DbusDict{}}, {"AAC", DbusDict{}}, {"aptX-HD", DbusDict{}}};
  REQUIRE(parse_bluealsa_codecs(dict) == std::vector<std::string>{"AAC", "SBC", "aptX-HD"});
  // An array of names, or of (name, properties) structs.
  REQUIRE(parse_bluealsa_codecs(DbusValue(DbusArray{"SBC", "LDAC"})) ==
          std::vector<std::string>{"SBC", "LDAC"});
  REQUIRE(parse_bluealsa_codecs(DbusValue(DbusArray{DbusArray{"SBC", DbusDict{}}})) ==
          std::vector<std::string>{"SBC"});
  // Nonsense and floods are cut down, not trusted.
  REQUIRE(parse_bluealsa_codecs(DbusValue(std::int64_t{3})).empty());
  DbusArray many;
  for (int i = 0; i < 100; ++i) many.emplace_back("C" + std::to_string(i));
  many.emplace_back(std::string(200, 'x'));
  REQUIRE(parse_bluealsa_codecs(DbusValue(many)).size() == 32);
}

TEST_CASE("BlueALSA's codec names map to ours, whatever their case", "[backends]") {
  using device::Codec;
  REQUIRE(codec_from_bluealsa("SBC") == Codec::kSbc);
  REQUIRE(codec_from_bluealsa("aac") == Codec::kAac);
  REQUIRE(codec_from_bluealsa("aptX") == Codec::kAptx);
  REQUIRE(codec_from_bluealsa("APTX-HD") == Codec::kAptxHd);
  REQUIRE(codec_from_bluealsa("LDAC") == Codec::kLdac);
  REQUIRE(codec_from_bluealsa("FastStream") == Codec::kOther);
  REQUIRE(codec_from_bluealsa("") == Codec::kOther);
  const std::vector<std::string> offered{"SBC", "aptX-HD", "FastStream"};
  REQUIRE(bluealsa_name_for(Codec::kAptxHd, offered) == "aptX-HD");
  REQUIRE_FALSE(bluealsa_name_for(Codec::kLdac, offered).has_value());
  REQUIRE_FALSE(bluealsa_name_for(Codec::kOther, offered).has_value());
}

TEST_CASE("Codec state lands on the devices BlueALSA plays to, and only on them", "[backends]") {
  auto devices = parse_devices(recorded());
  const auto pcms = parse_bluealsa_pcms(recorded_pcms());
  const std::map<std::string, std::vector<std::string>> available{
      {"AA:BB:CC:DD:EE:01", {"SBC", "AAC", "FastStream", "aac"}}};
  apply_codecs(devices, pcms, available);
  for (const auto& d : devices) {
    if (d.address.str() == "AA:BB:CC:DD:EE:01") {
      REQUIRE(d.codec == device::Codec::kAac);
      REQUIRE(d.codec_name == "AAC");
      // FastStream has no name of ours, so it cannot be chosen; the duplicate counts once.
      REQUIRE(d.codecs == std::vector<device::Codec>{device::Codec::kSbc, device::Codec::kAac});
    } else {
      REQUIRE_FALSE(d.codec.has_value());
      REQUIRE(d.codecs.empty());
    }
  }
  // BlueALSA gone: the state is cleared again.
  apply_codecs(devices, {}, {});
  for (const auto& d : devices) REQUIRE_FALSE(d.codec.has_value());
}

#include "bluez/auracast_probe.hpp"

TEST_CASE("auracast_01_the_spike_says_what_stops_a_broadcast", "[bluez][auracast]") {
  using namespace huysync::backends::bluez;
  AuracastFacts f;
  auto v = verdict(f);
  REQUIRE_FALSE(v.go);
  REQUIRE(v.missing.size() == 4);  // no adapter, no ISO sockets, no ISO feature, no broadcast source
  f = {true, true, true, true, "/org/bluez/hci0"};
  v = verdict(f);
  REQUIRE(v.go);
  REQUIRE(v.missing.empty());
  REQUIRE(v.note.find("BlueALSA") != std::string::npos);  // worth knowing, not a stop
  f.iso_feature = false;
  v = verdict(f);
  REQUIRE_FALSE(v.go);
  REQUIRE(v.missing.size() == 1);
  REQUIRE(v.missing[0].find("-E") != std::string::npos);
}
