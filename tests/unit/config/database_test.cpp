#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <iterator>

#include "huysync/config/device_database.hpp"
#include "huysync/config/legacy_import.hpp"
#include "huysync/config/lipsync_file.hpp"
#include "huysync/config/profile_store.hpp"
#include "huysync/config/zone_store.hpp"

#include "support/memory_store.hpp"
#include "support/temp_dir.hpp"

using namespace huysync;
using namespace huysync::config;
using namespace std::chrono_literals;

TEST_CASE("device database round-trips and prefers better sources", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  util::FakeWallClock wall(1'800'000'000);
  const DeviceId a{"AA:BB:CC:DD:EE:01"};
  {
    DeviceDatabase db(store, wall);
    REQUIRE(db.load().ok());  // missing file: empty
    db.record(a, "", 150ms, 5ms, "delay_report");
    REQUIRE(db.put(a, LatencyRecord{"sbc", 48000, 182.5, 0.4, "acoustic", 1'800'000'100, 0}).ok());
    REQUIRE(db.put(a, LatencyRecord{"aac", 44100, 230.0, 0.6, "acoustic", 1'800'000'200, 0}).ok());
    db.note_reconnect(a);
    REQUIRE(db.put(a, LatencyRecord{"x", 0, 9000.0, 0, "manual", 0, 0}).error().code ==
            ErrorCode::kOutOfRange);
  }
  DeviceDatabase db(store, wall);
  REQUIRE(db.load().ok());
  REQUIRE(db.records(a).size() == 3);
  REQUIRE(db.best(a, "sbc", 48000)->latency_ms == 182.5);
  REQUIRE(db.best(a, "aac", 44100)->latency_ms == 230.0);
  REQUIRE(db.best(a, "aac", 44100)->reconnects == 1);
  REQUIRE(db.best(a)->source == "acoustic");                     // acoustic beats the delay report
  REQUIRE(db.best(a, "ldac", 96000)->source == "delay_report");  // codec-specific misses fall back
  REQUIRE(*db.latency(a) == from_ms(db.best(a)->latency_ms));
  // Each codec keeps its own figure: a manual one for this codec beats an acoustic one stored without a
  // codec, and a lookup for a codec never takes another codec's.
  db.record(a, "aptx", 205ms, 0ms, "manual");
  REQUIRE(db.lookup(a, "aptx")->value == 205ms);
  REQUIRE(db.lookup(a, "aptx")->source == "manual");
  REQUIRE(db.lookup(a, "sbc")->value == from_ms(182.5));
  REQUIRE(db.lookup(a, "ldac")->source == "delay_report");  // nothing for ldac: the one without a codec
  REQUIRE_FALSE(db.latency(DeviceId{"none"}).has_value());
}

TEST_CASE("a corrupt device database is rejected and can be quarantined", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  util::FakeWallClock wall;
  for (
      const char* bad :
      {"{", "[]", R"({"schema":1})", R"({"schema":1,"devices":{"a":[{"codec":"sbc"}]}})",
       R"({"schema":1,"devices":{"a":[{"codec":"sbc","rate":1,"latency_ms":-5,"stddev_ms":0,"source":"x","measured_at":0}]}})"}) {
    REQUIRE(store.write(kDeviceDbKey, bad).ok());
    DeviceDatabase db(store, wall);
    INFO(bad);
    REQUIRE(db.load().error().code == ErrorCode::kCorrupt);
    REQUIRE(*store.read(kDeviceDbKey) == bad);  // never overwritten by a load
  }
  DeviceDatabase db(store, wall);
  REQUIRE_FALSE(db.load().ok());
  REQUIRE(db.quarantine_and_reset().ok());
  db.record(DeviceId{"x"}, "", 10ms, 1ms, "manual");
  REQUIRE(db.last_write_status().ok());
  DeviceDatabase again(store, wall);
  REQUIRE(again.load().ok());
  REQUIRE(again.size() == 1);
}

TEST_CASE("legacy offsets cache is imported as uncertain latencies", "[config]") {
  const std::string cache =
      "# bluealsa offsets\n"
      "AA:BB:CC:DD:EE:01 0\n"
      "aa:bb:cc:dd:ee:02=42.5\n"
      "AA:BB:CC:DD:EE:03,120\n"
      "AA:BB:CC:DD:EE:04 lots\n"
      "not-a-mac 12\n"
      "AA:BB:CC:DD:EE:05 99999\n"
      "\n";
  const auto parsed = parse_legacy_offsets(cache);
  REQUIRE(parsed.offsets.size() == 3);
  REQUIRE(parsed.offsets[1].address == DeviceId{"AA:BB:CC:DD:EE:02"});
  REQUIRE(parsed.offsets[1].offset_ms == 42.5);
  REQUIRE(parsed.rejected_lines.size() == 3);
  REQUIRE(parsed.rejected_lines[0].starts_with("line 5"));

  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  util::FakeWallClock wall;
  DeviceDatabase db(store, wall);
  REQUIRE(db.load().ok());
  db.record(DeviceId{"AA:BB:CC:DD:EE:03"}, "", 200ms, 1ms, "acoustic");  // a real measurement exists
  REQUIRE(*import_legacy_offsets(cache, db) == 2);
  REQUIRE(db.best(DeviceId{"AA:BB:CC:DD:EE:02"})->source == "imported");
  REQUIRE(db.best(DeviceId{"AA:BB:CC:DD:EE:02"})->stddev_ms == kImportedStddevMs);
  REQUIRE(db.best(DeviceId{"AA:BB:CC:DD:EE:03"})->latency_ms == 200.0);  // not replaced
}

TEST_CASE("profiles round-trip through TOML files", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  TomlProfileStore profiles(store);
  const api::Json p{
      {"members",
       api::Json::array({api::Json{
           {"id", "AA:BB:CC:DD:EE:01"},
           {"gain", 0.5},
           {"muted", false},
           {"route", "left"},
           {"trim_ms", -2.5},
           {"eq", api::Json::array({api::Json{
                      {"type", "peaking"}, {"frequency_hz", 100}, {"q", 0.7}, {"gain_db", 3.0}}})}}})},
      {"volume", 0.8},
      {"latency_mode", "balanced"}};
  REQUIRE(profiles.save("Living room", p).ok());
  REQUIRE(profiles.save("Living-room", p).ok());  // similar name, different file
  REQUIRE(TomlProfileStore::file_key("Living room") != TomlProfileStore::file_key("Living-room"));
  REQUIRE(TomlProfileStore::file_key("../../etc").starts_with("profiles/______etc-"));
  const auto back = profiles.load("Living room");
  REQUIRE(back.ok());
  REQUIRE((*back)["name"] == "Living room");
  REQUIRE((*back)["members"][0]["route"] == "left");
  REQUIRE((*back)["members"][0]["trim_ms"] == -2.5);
  REQUIRE((*back)["members"][0]["eq"][0]["frequency_hz"] == 100);
  REQUIRE(profiles.list() == std::vector<std::string>{"Living room", "Living-room"});
  REQUIRE(profiles.load("Nope").error().code == ErrorCode::kNotFound);
  REQUIRE(profiles.save("", p).error().code == ErrorCode::kInvalidArgument);
  // A truncated file is reported as corrupt and left alone.
  const auto key = TomlProfileStore::file_key("Living room");
  const std::string text = *store.read(key);
  REQUIRE(store.write(key, text.substr(0, text.size() / 3)).ok());
  REQUIRE(profiles.load("Living room").error().code == ErrorCode::kCorrupt);
  REQUIRE(*store.read(key) == text.substr(0, text.size() / 3));
}

TEST_CASE("scenes live in their own directory of the same store", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  TomlProfileStore profiles(store);
  TomlProfileStore scenes(store, "scenes");
  const api::Json s{{"members", api::Json::array()}, {"volume", 0.5}, {"at", "22:30"}};
  REQUIRE(scenes.save("Night", s).ok());
  REQUIRE(scenes.list() == std::vector<std::string>{"Night"});
  REQUIRE(profiles.list().empty());
  REQUIRE((*scenes.load("Night"))["at"] == "22:30");
  REQUIRE(TomlProfileStore::file_key("Night", "scenes").starts_with("scenes/Night-"));
  REQUIRE(store.read(TomlProfileStore::file_key("Night", "scenes")).ok());
}

TEST_CASE("the outputs the group has had round-trip through members.toml", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  TomlMemberStore members(store);
  REQUIRE(members.load()->empty());  // nothing saved yet: no history, no error
  const api::Json list =
      api::Json::array({api::Json{{"id", "bluealsa:AA:BB:CC:DD:EE:01"},
                                  {"name", "Kitchen"},
                                  {"gain", 0.5},
                                  {"muted", false},
                                  {"route", "custom"},
                                  {"matrix", {{"ll", 1.0}, {"lr", 0.5}, {"rl", 0.0}, {"rr", 1.0}}},
                                  {"trim_ms", 3.5},
                                  {"eq", api::Json::array()}},
                        api::Json{{"id", "spk1"},
                                  {"gain", 1.0},
                                  {"muted", true},
                                  {"route", "mono"},
                                  {"trim_ms", 0.0},
                                  {"eq", api::Json::array()}}});
  REQUIRE(members.save(list).ok());
  const auto back = members.load();
  REQUIRE(back.ok());
  REQUIRE(*back == list);
  REQUIRE(members.save(api::Json::array()).ok());
  REQUIRE(members.load()->empty());
  REQUIRE(members.save(api::Json::object()).error().code == ErrorCode::kInvalidArgument);
  // A damaged file is moved aside, so the next save starts clean and the evidence is kept.
  REQUIRE(store.write(TomlMemberStore::kKey, "schema = 1\nmembers = [ { id = ").ok());
  REQUIRE(members.load().error().code == ErrorCode::kCorrupt);
  REQUIRE(store.read(TomlMemberStore::kKey).error().code == ErrorCode::kNotFound);
  REQUIRE(store.read(std::string(TomlMemberStore::kKey) + ".corrupt").ok());
  REQUIRE(members.load()->empty());
}

TEST_CASE("the lip-sync file holds the latest figure and goes away with the daemon", "[config][lipsync]") {
  test::MemoryStore store;
  REQUIRE(lipsync_json(std::chrono::microseconds(243'456)) == "{\"schema\": 1, \"latency_ms\": 243.5}\n");
  REQUIRE(lipsync_json(Duration{-5}) == "{\"schema\": 1, \"latency_ms\": 0.0}\n");
  {
    LipsyncFile f(store);
    f.clear();  // nothing written: nothing removed
    REQUIRE(store.write(kLipsyncKey, "someone else's").ok());
    {
      LipsyncFile other(store);
    }  // never wrote, so it leaves the file alone
    REQUIRE(*store.read(kLipsyncKey) == "someone else's");
    f.report(std::chrono::milliseconds(180));
    REQUIRE(*store.read(kLipsyncKey) == "{\"schema\": 1, \"latency_ms\": 180.0}\n");
    f.report(std::chrono::milliseconds(220));
    REQUIRE(store.read(kLipsyncKey)->find("220.0") != std::string::npos);
  }
  REQUIRE(store.read(kLipsyncKey).error().code == ErrorCode::kNotFound);  // removed on the way out
}

TEST_CASE("the player add-ons read the file and key the daemon writes", "[config][lipsync]") {
  // The add-ons are Lua and are not run here; this keeps them pointed at what the daemon writes.
  for (const char* addon : {"addons/mpv/huysync-lipsync.lua", "addons/vlc/huysync_lipsync.lua"}) {
    std::ifstream f(std::string(HUYSYNC_SOURCE_DIR) + "/" + addon);
    INFO(addon);
    REQUIRE(f.good());
    const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    REQUIRE(text.find(std::string("/huysync/") + kLipsyncKey) != std::string::npos);
    REQUIRE(text.find("\"latency_ms\"") != std::string::npos);
    REQUIRE(lipsync_json(std::chrono::milliseconds(1)).find("\"latency_ms\"") != std::string::npos);
    REQUIRE(text.find("//") == std::string::npos);  // VLC 3 embeds Lua 5.2: no integer-division operator
  }
}

TEST_CASE("zone names round-trip through zones.toml; a damaged file is set aside", "[config][zones]") {
  test::MemoryStore store;
  TomlZoneStore zones(store);
  REQUIRE(zones.load().empty());
  REQUIRE(zones.save({"kitchen", "patio"}).ok());
  REQUIRE(zones.load() == std::vector<std::string>{"kitchen", "patio"});
  REQUIRE(zones.save({}).ok());
  REQUIRE(zones.load().empty());
  REQUIRE(store.write(TomlZoneStore::kKey, "names = [ \"half").ok());
  REQUIRE(zones.load().empty());
  REQUIRE(store.read(std::string(TomlZoneStore::kKey) + ".corrupt").ok());
}
