#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "huysync/config/device_database.hpp"
#include "huysync/ownership/ownership_coordinator.hpp"

#include "fake/fake_desktop_volume.hpp"
#include "fake/fake_takeover.hpp"
#include "fake/memory_store.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {
std::string kind(const Json& r) { return ApiHarness::error_kind(r); }
}  // namespace

TEST_CASE("engine commands", "[api]") {
  ApiHarness h;
  auto st = h.call("engine.status");
  REQUIRE(st["result"]["running"] == true);
  REQUIRE(st["result"]["protocol"] == 1);
  REQUIRE(kind(h.call("engine.status", {{"x", 1}})) == "invalid_argument");

  auto r = h.call("engine.set_latency_mode", {{"mode", "safe"}});
  REQUIRE(kind(r) == "ok");
  REQUIRE(h.engine().status().latency_mode == sync::LatencyMode::kSafe);
  REQUIRE(kind(h.call("engine.set_latency_mode", {{"mode", "warp"}})) == "out_of_range");
  REQUIRE(kind(h.call("engine.set_latency_mode", {{"mode", "custom"}})) == "invalid_argument");
  REQUIRE(kind(h.call("engine.set_latency_mode", {{"mode", "custom"}, {"ms", 10}})) == "out_of_range");
  REQUIRE(kind(h.call("engine.set_latency_mode", {{"mode", "custom"}, {"ms", 600}})) == "ok");
  REQUIRE(h.engine().status().group_latency == 600ms);

  REQUIRE(kind(h.call("engine.set_resampler_quality", {{"quality", "best"}})) == "ok");
  REQUIRE(h.engine().config().quality == dsp::ResamplerQuality::kBest);
  REQUIRE(kind(h.call("engine.set_resampler_quality", {{"quality", 3}})) == "invalid_argument");

  REQUIRE(kind(h.call("engine.shutdown")) == "ok");
  h.server().run_pending();
  REQUIRE(h.shutdown_requested);
  REQUIRE(kind(h.call("engine.nonexistent")) == "not_found");
}

TEST_CASE("source commands", "[api]") {
  ApiHarness h;
  auto l = h.call("source.list");
  REQUIRE(l["result"]["kinds"].size() == 3);  // the harness's tone, ramp and noise
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}, {"params", {{"frequency", 1000}}}})) == "ok");
  REQUIRE(h.engine().status().source_name == "tone");
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}, {"params", {{"frequency", 1e9}}}})) ==
          "out_of_range");
  REQUIRE(kind(h.call("source.select", {{"kind", "radio"}})) == "not_found");
  REQUIRE(kind(h.call("source.select", {})) == "invalid_argument");
}

TEST_CASE("device and group commands", "[api]") {
  ApiHarness h;
  auto l = h.call("device.list");
  REQUIRE(l["result"]["outputs"].size() == 3);
  REQUIRE(l["result"]["outputs"][0]["in_group"] == false);

  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 70}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk2"}})) == "ok");  // uses the delay report: 130 ms
  REQUIRE(h.engine().output(DeviceId{"spk2"})->downstream_latency == 130ms);
  REQUIRE(h.engine().output(DeviceId{"spk0"})->downstream_latency == 70ms);
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "already_exists");
  REQUIRE(kind(h.call("group.add", {{"id", "nope"}})) == "not_found");
  REQUIRE(kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 5000}})) == "out_of_range");
  REQUIRE(kind(h.call("group.add", {{"id", std::string("bad\nid")}})) == "invalid_argument");
  REQUIRE(h.call("device.list")["result"]["outputs"][0]["in_group"] == true);
  REQUIRE(h.call("group.list")["result"]["members"].size() == 2);

  REQUIRE(kind(h.call("group.set_volume", {{"gain", 0.5}})) == "ok");
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params.master_gain == 0.5F);
  REQUIRE(kind(h.call("group.set_volume", {{"gain", -1}})) == "out_of_range");

  REQUIRE(kind(h.call("group.remove", {{"id", "spk0"}})) == "ok");
  REQUIRE_FALSE(h.engine().output(DeviceId{"spk0"}).has_value());
  REQUIRE(kind(h.call("group.remove", {{"id", "spk0"}})) == "not_found");

  REQUIRE(kind(h.call("device.set_codec", {{"id", "spk2"}, {"codec", "ldac"}})) ==
          "not_found");  // not Bluetooth
  REQUIRE(kind(h.call("device.set_codec", {{"id", "spk2"}, {"codec", "mp3"}})) == "out_of_range");
}

TEST_CASE("Bluetooth commands return jobs and report through events", "[api]") {
  ApiHarness h;
  h.bluetooth().add_nearby(
      device::BluetoothDevice{DeviceId{"AA:BB:CC:DD:EE:01"}, "Speaker", false, false, false, {}, {}});
  auto scan = h.call("device.scan", {{"on", true}});
  REQUIRE(scan["result"]["job"].get<std::string>().starts_with("bt-"));
  h.bluetooth().run_pending();
  REQUIRE(h.call("device.list")["result"]["bluetooth"].size() == 1);
  REQUIRE(kind(h.call("device.pair", {{"address", "AA:BB:CC:DD:EE:01"}})) == "ok");
  REQUIRE(kind(h.call("device.connect", {{"address", "AA:BB:CC:DD:EE:01"}})) == "ok");
  h.bluetooth().run_pending();
  REQUIRE(h.call("device.list")["result"]["bluetooth"][0]["connected"] == true);
  bool saw_done = false;
  for (const auto& e : h.events()) {
    if (e["method"] == "event" && e["params"]["type"] == "job" && e["params"]["op"] == "connect") {
      saw_done = e["params"]["state"] == "done";
    }
  }
  REQUIRE(saw_done);
}

namespace {

// A Bluetooth speaker playing in the group: its output id carries its address, as BlueALSA's do.
constexpr const char* kSpeaker = "AA:BB:CC:DD:EE:02";
constexpr const char* kSpeakerOutput = "fake:AA:BB:CC:DD:EE:02";

void add_codec_speaker(ApiHarness& h, std::vector<device::Codec> codecs) {
  device::BluetoothDevice d{DeviceId{kSpeaker}, "Speaker", true, true, true, {}, {}};
  d.codec = device::Codec::kSbc;
  d.codec_name = "SBC";
  d.codecs = std::move(codecs);
  h.bluetooth().add_known(d);
  auto c = fake_config(kSpeakerOutput, 48000, 20.0, std::chrono::milliseconds(180), 9);
  c.info.kind = device::DeviceKind::kBluetooth;
  h.provider().add(c);
}

int codec_events(ApiHarness& h, const char* key) {
  int n = 0;
  for (const auto& e : h.events()) {
    if (e["method"] == "event" && e["params"]["type"] == "codec_changed" && e["params"].contains(key)) ++n;
  }
  return n;
}

}  // namespace

TEST_CASE("device.list shows each speaker's codec and the ones it can switch to", "[api]") {
  ApiHarness h;
  add_codec_speaker(h, {device::Codec::kSbc, device::Codec::kAac, device::Codec::kLdac});
  const auto l = h.call("device.list")["result"];
  REQUIRE(l["bluetooth"][0]["codec"] == "sbc");
  REQUIRE(l["bluetooth"][0]["codecs"] == api::Json::array({"sbc", "aac", "ldac"}));
  bool found = false;
  for (const auto& o : l["outputs"]) {
    if (o["id"] == kSpeakerOutput) {
      found = true;
      REQUIRE(o["codec"] == "sbc");
      REQUIRE(o["codecs"].size() == 3);
    } else {
      REQUIRE_FALSE(o.contains("codec"));  // not a Bluetooth speaker: nothing to show
    }
  }
  REQUIRE(found);
}

TEST_CASE("device.set_codec switches a speaker and says when it must be measured again", "[api]") {
  ApiHarness h;
  add_codec_speaker(h, {device::Codec::kSbc, device::Codec::kAac});
  REQUIRE(kind(h.call("group.add", {{"id", kSpeakerOutput}, {"latency_ms", 180}})) == "ok");
  const auto r = h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "aac"}});
  REQUIRE(r["result"]["changed"] == true);
  REQUIRE(r["result"]["job"].get<std::string>().starts_with("bt-"));
  REQUIRE(h.bluetooth().run_pending() == 1);
  h.call("state.get");  // runs what the job's completion posted to the control thread
  REQUIRE(h.call("device.list")["result"]["bluetooth"][0]["codec"] == "aac");
  // A single output has nothing to be measured against: the event asks for a measurement instead.
  REQUIRE(codec_events(h, "measure") == 1);
  // The same codec again changes nothing and starts no job.
  const auto same = h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "aac"}});
  REQUIRE(same["result"]["changed"] == false);
  REQUIRE(h.bluetooth().run_pending() == 0);
}

TEST_CASE("device.set_codec refuses what the speaker or the backend cannot do", "[api]") {
  ApiHarness h;
  add_codec_speaker(h, {device::Codec::kSbc, device::Codec::kAac});
  const auto ldac = h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "ldac"}});
  REQUIRE(kind(ldac) == "invalid_argument");
  REQUIRE(ldac["error"]["message"].get<std::string>().find("sbc, aac") != std::string::npos);
  REQUIRE(kind(h.call("device.set_codec", {{"id", "fake:AA:BB:CC:DD:EE:09"}, {"codec", "aac"}})) ==
          "not_found");
  // The bare address works too.
  REQUIRE(kind(h.call("device.set_codec", {{"id", kSpeaker}, {"codec", "aac"}})) == "ok");
  REQUIRE(h.bluetooth().run_pending() == 1);

  // A backend that lists no codecs (an older BlueALSA, or Windows) offers no choice.
  add_codec_speaker(h, {});
  REQUIRE(kind(h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "aac"}})) == "unsupported");

  // A switch the speaker turns down is reported as a failed job and changes nothing.
  add_codec_speaker(h, {device::Codec::kSbc, device::Codec::kAac});
  const int before = codec_events(h, "codec");
  h.bluetooth().fail_next(device::BluetoothOp::kSelectCodec, "Operation not permitted");
  REQUIRE(kind(h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "aac"}})) == "ok");
  h.bluetooth().run_pending();
  h.call("state.get");
  REQUIRE(h.call("device.list")["result"]["bluetooth"][0]["codec"] == "sbc");
  REQUIRE(codec_events(h, "codec") == before);

  device::BluetoothDevice off{DeviceId{kSpeaker}, "Speaker", true, true, false, {}, {}};
  off.codecs = {device::Codec::kSbc, device::Codec::kAac};
  h.bluetooth().add_known(off);
  REQUIRE(kind(h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "aac"}})) == "unavailable");
}

TEST_CASE("device.set_codec measures the speaker again when the group measures by itself", "[api]") {
  ApiHarness h;
  add_codec_speaker(h, {device::Codec::kSbc, device::Codec::kAac});
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 60}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", kSpeakerOutput}, {"latency_ms", 180}})) == "ok");
  REQUIRE(kind(h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "aac"}})) == "ok");
  h.bluetooth().run_pending();
  h.call("state.get");
  // Without a calibration service the event says so rather than starting a job that cannot run.
  REQUIRE(codec_events(h, "measure") == 1);
  REQUIRE(codec_events(h, "job") == 0);
}

TEST_CASE("codec policy auto picks each speaker's codec when the group changes", "[api][codec]") {
  ApiHarness h;
  h.bluetooth().set_immediate(true);
  add_codec_speaker(h, {device::Codec::kSbc, device::Codec::kAac, device::Codec::kLdac});
  const auto r = h.call("group.configure", {{"codec_policy", "auto"}});
  REQUIRE(r["result"]["codec_policy"] == "auto");
  REQUIRE(kind(h.call("group.add", {{"id", kSpeakerOutput}, {"latency_ms", 180}})) == "ok");
  h.run(std::chrono::seconds(1));  // a tick: the speaker joined, so the governor acts
  h.call("state.get");
  const auto l = h.call("device.list")["result"];
  REQUIRE(l["bluetooth"][0]["codec"] == "ldac");
  bool reason = false;
  for (const auto& o : l["outputs"]) {
    if (o["id"] == kSpeakerOutput) reason = o.value("codec_reason", "") == "the best it offers";
  }
  REQUIRE(reason);
  REQUIRE(codec_events(h, "reason") == 1);
  // Nothing changes after that while the group stays the same.
  h.run(std::chrono::seconds(5));
  REQUIRE(codec_events(h, "codec") == 1);
  // Back to fixed: the governor leaves codecs alone.
  REQUIRE(h.call("group.configure", {{"codec_policy", "fixed"}})["result"]["codec_policy"] == "fixed");
}

TEST_CASE("a codec measured before keeps its delay when the speaker switches back to it", "[api][codec]") {
  backends::fake::MemoryStore store;
  util::FakeWallClock wall{1'790'000'000};
  config::DeviceDatabase db(store, wall);
  api::Services extra;
  extra.latencies = &db;
  ApiHarness h(extra);
  add_codec_speaker(h, {device::Codec::kSbc, device::Codec::kAac});
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 60}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", kSpeakerOutput}, {"latency_ms", 180}})) == "ok");
  // Measured by hand while it plays aac; then it goes to sbc and back.
  REQUIRE(kind(h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "aac"}})) == "ok");
  h.bluetooth().run_pending();
  h.call("state.get");
  REQUIRE(kind(h.call("output.set_latency", {{"id", kSpeakerOutput}, {"latency_ms", 231}})) == "ok");
  REQUIRE(kind(h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "sbc"}})) == "ok");
  h.bluetooth().run_pending();
  h.call("state.get");
  REQUIRE(kind(h.call("device.set_codec", {{"id", kSpeakerOutput}, {"codec", "aac"}})) == "ok");
  h.bluetooth().run_pending();
  h.call("state.get");
  int remembered = 0;
  for (const auto& e : h.events()) {
    if (e["method"] == "event" && e["params"]["type"] == "codec_changed" && e["params"]["codec"] == "aac" &&
        e["params"].contains("latency_ms"))
      remembered += e["params"]["latency_ms"] == 231.0 ? 1 : 0;
  }
  REQUIRE(remembered == 1);
  REQUIRE(h.engine().output(DeviceId{kSpeakerOutput})->downstream_latency == 231ms);
}

TEST_CASE("a speaker running down is warned about, fades out, and rejoins once charged", "[api][battery]") {
  ApiHarness h;
  add_codec_speaker(h, {});
  auto charge = [&](int percent) {
    device::BluetoothDevice d{DeviceId{kSpeaker}, "Speaker", true, true, true, {}, {}};
    d.battery = static_cast<std::uint8_t>(percent);
    h.bluetooth().add_known(d);
  };
  charge(60);
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 60}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", kSpeakerOutput}, {"latency_ms", 180}})) == "ok");
  REQUIRE(kind(h.call("output.set_gain", {{"id", kSpeakerOutput}, {"gain", 0.8}})) == "ok");
  h.run(1s);
  auto changes = [&](const char* change) {
    int n = 0;
    for (const auto& e : h.events()) {
      if (e["method"] == "event" && e["params"]["type"] == "battery" && e["params"]["change"] == change) ++n;
    }
    return n;
  };
  charge(18);
  h.run(1s);
  REQUIRE(changes("warn") == 1);
  charge(9);
  h.run(1s);
  REQUIRE(changes("low") == 1);
  // Nearly empty: it fades over three seconds, then leaves the group, while the other output plays on.
  charge(4);
  h.run(1s);
  REQUIRE(changes("leave") == 1);
  REQUIRE(h.engine().output(DeviceId{kSpeakerOutput}).has_value());
  REQUIRE(h.engine().output(DeviceId{kSpeakerOutput})->params.gain < 0.8F);
  h.run(3s);
  REQUIRE_FALSE(h.engine().output(DeviceId{kSpeakerOutput}).has_value());
  REQUIRE(h.engine().output(DeviceId{"spk0"}).has_value());
  // Charged: it comes back with its own volume, not the faded one.
  charge(25);
  h.run(1s);
  REQUIRE_FALSE(h.engine().output(DeviceId{kSpeakerOutput}).has_value());
  charge(35);
  h.run(1s);
  REQUIRE(changes("charged") == 1);
  REQUIRE(h.engine().output(DeviceId{kSpeakerOutput}).has_value());
  REQUIRE(h.engine().output(DeviceId{kSpeakerOutput})->params.gain == 0.8F);
  REQUIRE(h.call("group.list")["result"]["members"].size() == 2);
}

TEST_CASE("a speaker alone in the group is warned about but never faded out", "[api][battery]") {
  ApiHarness h;
  add_codec_speaker(h, {});
  device::BluetoothDevice d{DeviceId{kSpeaker}, "Speaker", true, true, true, {}, {}};
  d.battery = 3;
  h.bluetooth().add_known(d);
  REQUIRE(kind(h.call("group.add", {{"id", kSpeakerOutput}, {"latency_ms", 180}})) == "ok");
  h.run(5s);
  REQUIRE(h.engine().output(DeviceId{kSpeakerOutput}).has_value());
  const auto m = h.call("group.list")["result"]["members"][0];
  REQUIRE(m["battery"] == 3);
  REQUIRE(m["battery_level"] == "leave");
}

TEST_CASE("clearer dialogue and mono are set for the group and shown in its state", "[api][hearing]") {
  ApiHarness h;
  const auto r = h.call("group.set_voice", {{"dialogue", true}, {"amount", 0.7}});
  REQUIRE(r["result"]["dialogue"] == true);
  REQUIRE(r["result"]["mono"] == false);
  REQUIRE(kind(h.call("group.set_voice", {{"mono", true}})) == "ok");
  const auto v = h.call("state.get")["result"]["group"]["voice"];
  REQUIRE(v["dialogue"] == true);
  REQUIRE(v["amount"] == 0.7);
  REQUIRE(v["mono"] == true);
  REQUIRE(kind(h.call("group.set_voice", {{"amount", 2}})) == "out_of_range");
}

TEST_CASE("a hearing check is saved, applied to an output, kept with it, and played as tones",
          "[api][hearing]") {
  test::MemoryProfiles hearing;
  api::Services extra;
  extra.hearing = &hearing;
  ApiHarness h(extra);
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"latency_ms", 60}})) == "ok");
  const Json points =
      Json::array({Json{{"hz", 500}, {"level_db", -70}}, Json{{"hz", 2000}, {"level_db", -60}},
                   Json{{"hz", 4000}, {"level_db", -50}}});
  const auto saved = h.call("hearing.save", {{"name", "dad"}, {"points", points}});
  REQUIRE(saved["result"]["bands"].size() == 2);
  REQUIRE(h.call("hearing.list")["result"]["profiles"][0]["name"] == "dad");
  REQUIRE(kind(h.call("output.set_hearing", {{"id", "spk0"}, {"profile", "dad"}})) == "ok");
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params.hearing.bands[0].enabled);
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params.eq == dsp::EqSettings{});  // its own EQ is untouched
  // Kept with the output: what is remembered for its return has the bands.
  h.run(2s);
  bool kept = false;
  for (const auto& m : h.members().stored) kept = kept || (m["id"] == "spk0" && m["hearing"].size() == 2);
  REQUIRE(kept);
  REQUIRE(kind(h.call("output.set_hearing", {{"id", "spk0"}, {"off", true}})) == "ok");
  REQUIRE_FALSE(h.engine().output(DeviceId{"spk0"})->params.hearing.bands[0].enabled);
  REQUIRE(kind(h.call("output.set_hearing", {{"id", "spk0"}, {"profile", "nobody"}})) == "not_found");
  REQUIRE(kind(h.call("hearing.save", {{"name", "x"}, {"points", Json::array({Json{{"hz", 500}}})}})) ==
          "invalid_argument");
  // A test tone in the left ear plays on the output and finishes.
  const auto t =
      h.call("hearing.tone", {{"id", "spk0"}, {"hz", 1000}, {"level_db", -40}, {"ear", "left"}, {"ms", 300}});
  REQUIRE(t["result"]["ear"] == "left");
  REQUIRE_FALSE(h.engine().probe_finished(DeviceId{"spk0"}));
  h.run(2s);
  REQUIRE(h.engine().probe_finished(DeviceId{"spk0"}));
  REQUIRE(kind(h.call("hearing.tone", {{"id", "spk1"}, {"hz", 1000}, {"level_db", -40}})) == "not_found");
  REQUIRE(kind(h.call("hearing.tone", {{"id", "spk0"}, {"hz", 1000}, {"level_db", 0}})) == "out_of_range");
}

TEST_CASE("shortcuts are read, changed, refused and reset through the API", "[api][shortcuts]") {
  ApiHarness h;
  const auto t = h.call("shortcuts.get")["result"]["actions"];
  REQUIRE(t[0]["id"] == "night");
  REQUIRE(t[0]["web"] == "n");
  REQUIRE(t[0]["default_tui"] == "n");
  const auto changed = h.call("shortcuts.set", {{"ui", "web"}, {"action", "night"}, {"key", "N"}});
  REQUIRE(changed["result"]["actions"][0]["web"] == "N");
  bool told = false;
  for (const auto& e : h.events())
    told = told || (e["method"] == "event" && e["params"]["type"] == "shortcuts_changed");
  REQUIRE(told);
  REQUIRE(kind(h.call("shortcuts.set", {{"ui", "web"}, {"action", "mono"}, {"key", "N"}})) ==
          "already_exists");
  REQUIRE(kind(h.call("shortcuts.set", {{"ui", "tui"}, {"action", "volume_up"}, {"key", "+"}})) ==
          "not_found");
  REQUIRE(kind(h.call("shortcuts.reset", {{"ui", "web"}})) == "ok");
  REQUIRE(h.call("shortcuts.get")["result"]["actions"][0]["web"] == "n");
}

TEST_CASE("device.rename names an output everywhere and gives it back its own", "[api]") {
  ApiHarness h;
  const auto id = h.call("device.list")["result"]["outputs"][0]["id"].get<std::string>();
  const auto own = h.call("device.list")["result"]["outputs"][0]["name"].get<std::string>();
  REQUIRE(kind(h.call("group.add", {{"id", id}, {"latency_ms", 40}, {"calibrate", false}})) == "ok");
  const auto r = h.call("device.rename", {{"id", id}, {"name", "Kitchen"}});
  REQUIRE(r["result"]["name"] == "Kitchen");
  REQUIRE(r["result"]["own_name"] == own);
  const auto listed = h.call("device.list")["result"]["outputs"][0];
  REQUIRE(listed["name"] == "Kitchen");
  REQUIRE(listed["own_name"] == own);
  REQUIRE(h.call("state.get")["result"]["outputs"][id]["name"] == "Kitchen");
  bool told = false;
  for (const auto& e : h.events())
    told = told || (e["method"] == "event" && e["params"]["type"] == "device_changed" &&
                    e["params"]["change"] == "renamed");
  REQUIRE(told);
  REQUIRE(h.call("device.rename", {{"id", id}, {"name", ""}})["result"]["name"] == own);
  REQUIRE_FALSE(h.call("device.list")["result"]["outputs"][0].contains("own_name"));
  REQUIRE(kind(h.call("device.rename", {{"id", "nope"}, {"name", "x"}})) == "not_found");
  REQUIRE(kind(h.call("device.rename", {{"id", id}, {"name", std::string(65, 'x')}})) != "ok");
  REQUIRE(kind(h.call("device.rename", {{"id", id}, {"name", "a\nb"}})) == "invalid_argument");
}

TEST_CASE("finding_01_no_shell", "[api][regression]") {
  // v12 pasted the argument of ADD into system("bluetoothctl pair %s") as root. Here a hostile address is
  // rejected by the API before any backend sees it, and no backend shells out (check_forbidden.sh).
  ApiHarness h;
  for (const char* evil : {"AA:BB:CC:DD:EE:FF; rm -rf ~", "$(reboot)", "AA:BB:CC:DD:EE:F`", "../../etc"}) {
    for (const char* op : {"device.pair", "device.connect", "device.forget"}) {
      REQUIRE(kind(h.call(op, {{"address", evil}})) != "ok");
    }
  }
  REQUIRE(h.bluetooth().run_pending() == 0);  // nothing reached the Bluetooth backend
}

TEST_CASE("output commands", "[api]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk1"}, {"latency_ms", 100}})) == "ok");
  const DeviceId id{"spk1"};
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk1"}, {"gain", 0.25}})) == "ok");
  REQUIRE(h.engine().output(id)->params.gain == 0.25F);
  REQUIRE(kind(h.call("output.mute", {{"id", "spk1"}, {"muted", true}})) == "ok");
  REQUIRE(h.engine().output(id)->params.muted);
  REQUIRE(kind(h.call("output.mute", {{"id", "spk1"}, {"muted", "yes"}})) == "invalid_argument");
  REQUIRE(kind(h.call("output.set_route", {{"id", "spk1"}, {"route", "left"}})) == "ok");
  REQUIRE(dsp::route_of(h.engine().output(id)->params.mix) == dsp::RouteMode::kLeft);
  REQUIRE(kind(h.call("output.set_route", {{"id", "spk1"}, {"route", "up"}})) == "out_of_range");
  Json bands = Json::array({Json{{"type", "peaking"}, {"frequency_hz", 1000}, {"q", 1.0}, {"gain_db", 3}}});
  REQUIRE(kind(h.call("output.set_eq", {{"id", "spk1"}, {"bands", bands}})) == "ok");
  REQUIRE(h.engine().output(id)->params.eq.bands[0].enabled);
  bands[0]["frequency_hz"] = 50000;
  REQUIRE(kind(h.call("output.set_eq", {{"id", "spk1"}, {"bands", bands}})) == "out_of_range");
  REQUIRE(kind(h.call("output.set_trim", {{"id", "spk1"}, {"trim_ms", -10}})) == "ok");
  REQUIRE(h.engine().output(id)->downstream_latency == 90ms);
  REQUIRE(kind(h.call("output.set_trim", {{"id", "spk1"}, {"trim_ms", 900}})) == "out_of_range");
  REQUIRE(kind(h.call("output.set_latency", {{"id", "spk1"}, {"latency_ms", 150}})) == "ok");
  REQUIRE(h.engine().output(id)->downstream_latency == 140ms);  // latency + trim
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk0"}, {"gain", 1}})) == "not_found");
}

TEST_CASE("finding_05_parameters_are_range_checked", "[api][regression]") {
  // v12 accepted any VOLUME, negative or 100x. Here out-of-range values are rejected and nothing changes.
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk0"}, {"gain", 0.5}})) == "ok");
  for (const Json& bad : {Json(-1), Json(100), Json(1e308), Json("0.5"), Json(nullptr), Json::array()}) {
    REQUIRE(kind(h.call("output.set_gain", {{"id", "spk0"}, {"gain", bad}})) != "ok");
  }
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params.gain == 0.5F);
}

TEST_CASE("profiles save and load through the API", "[api]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("group.add", {{"id", "spk1"}})) == "ok");
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk1"}, {"gain", 0.3}})) == "ok");
  REQUIRE(kind(h.call("output.set_trim", {{"id", "spk1"}, {"trim_ms", 4}})) == "ok");
  REQUIRE(kind(h.call("group.save_profile", {{"name", "Living room"}})) == "ok");
  REQUIRE(kind(h.call("group.remove", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk1"}, {"gain", 1.0}})) == "ok");
  REQUIRE(h.call("group.list_profiles")["result"]["profiles"][0] == "Living room");
  REQUIRE(kind(h.call("group.load_profile", {{"name", "Living room"}})) == "ok");
  REQUIRE(h.engine().outputs().size() == 2);
  REQUIRE(h.engine().output(DeviceId{"spk1"})->params.gain == 0.3F);
  REQUIRE(kind(h.call("group.load_profile", {{"name", "Kitchen"}})) == "not_found");
  h.profiles().profiles["broken"] = Json{{"name", "broken"}, {"members", "oops"}};
  REQUIRE(kind(h.call("group.load_profile", {{"name", "broken"}})) == "corrupt");
  REQUIRE(h.engine().outputs().size() == 2);  // a bad profile changes nothing
}

TEST_CASE("telemetry arrives at the requested rate and matches engine state", "[api]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  REQUIRE(kind(h.call("telemetry.subscribe", {{"rate_hz", 25}})) == "out_of_range");
  REQUIRE(kind(h.call("telemetry.subscribe", {{"rate_hz", 10}})) == "ok");
  h.events().clear();
  h.run(2s);
  std::vector<Json> frames;
  for (const auto& e : h.events()) {
    if (e["method"] == "telemetry") frames.push_back(e["params"]);
  }
  REQUIRE(frames.size() >= 19);
  REQUIRE(frames.size() <= 21);
  const auto& last = frames.back();
  const auto o = h.engine().output(DeviceId{"spk0"});
  REQUIRE(last["devices"][0]["id"] == "spk0");
  REQUIRE(last["devices"][0]["state"] == std::string(engine::to_string(o->state)));
  REQUIRE(last["engine"]["source"] == "tone");
  REQUIRE(std::abs(last["devices"][0]["sync_error_ms"].get<double>() - o->sync_error_ms) < 1.0);
  // Device state changes arrive as events.
  bool saw_locked = false;
  for (const auto& e : h.events()) {
    if (e["method"] == "event" && e["params"]["type"] == "device_state" && e["params"]["state"] == "locked")
      saw_locked = true;
  }
  REQUIRE(saw_locked);
  REQUIRE(kind(h.call("telemetry.unsubscribe")) == "ok");
  h.events().clear();
  h.run(1s);
  for (const auto& e : h.events()) REQUIRE(e["method"] != "telemetry");
}

TEST_CASE("malformed requests never reach the engine", "[api]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  const auto before = h.engine().output(DeviceId{"spk0"})->params;
  for (const char* text :
       {"{", "null", "[]", R"({"jsonrpc":"2.0","id":1})",
        R"({"jsonrpc":"2.0","id":1,"method":"output.set_gain","params":{"id":"spk0","gain":9}})",
        R"({"jsonrpc":"2.0","id":1,"method":"output.set_gain","params":"gain=0"})"}) {
    const auto r = h.raw(text);
    REQUIRE(r.contains("error"));
  }
  REQUIRE(h.engine().output(DeviceId{"spk0"})->params == before);
}

TEST_CASE("calibration commands need the service", "[api]") {
  ApiHarness h;
  REQUIRE(kind(h.call("calibration.start")) == "unavailable");
  REQUIRE(kind(h.call("calibration.report")) == "unavailable");
  REQUIRE(kind(h.call("calibration.verify", {{"id", "spk0"}})) == "unavailable");
  REQUIRE(kind(h.call("calibration.cancel", {{"job", 99}})) == "not_found");
  REQUIRE(kind(h.call("job.status", {{"job", 99}})) == "not_found");
}

TEST_CASE("ownership commands take the outputs over and give them back", "[api][ownership]") {
  backends::fake::MemoryStore store;
  backends::fake::FakeTakeoverPlatform platform;
  ownership::OwnershipCoordinator owner(platform, store);
  api::Services extra;
  extra.ownership = &owner;
  ApiHarness h(extra);

  auto get = h.call("ownership.get")["result"];
  REQUIRE(get["available"] == true);
  REQUIRE(get["state"] == "released");

  const auto finished = [&h](const Json& start) {
    REQUIRE(kind(start) == "ok");
    h.server().run_pending();  // runs the job inline, then delivers what it posted
    h.server().run_pending();
    return h.call("job.status", {{"job", start["result"]["job"]}})["result"];
  };

  auto job = finished(h.call("ownership.takeover"));
  REQUIRE(job["state"] == "done");
  REQUIRE(job["result"]["state"] == "owned");
  REQUIRE_FALSE(job["result"]["held"].empty());
  REQUIRE(h.call("ownership.get")["result"]["state"] == "owned");
  REQUIRE(platform.state().cards.at("0") == backends::fake::FakeTakeoverPlatform::Holder::kDaemon);

  // The headphone jack: switched on the card held, reported, and refused when it is not a route.
  REQUIRE(get["jack_route"] == "auto");
  auto jack = h.call("ownership.set_jack_route", {{"route", "headphones"}});
  REQUIRE(kind(jack) == "ok");
  REQUIRE(jack["result"]["jack_route"] == "headphones");
  REQUIRE(platform.state().jacks.at("0") == device::JackRoute::kHeadphones);
  REQUIRE(h.call("state.get")["result"]["ownership"]["jack_route"] == "headphones");
  REQUIRE(kind(h.call("ownership.set_jack_route", {{"route", "left"}})) == "out_of_range");

  // Giving the outputs back empties the group first: nothing plays on a device as it changes hands.
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
  REQUIRE(h.engine().outputs().size() == 1);
  job = finished(h.call("ownership.release"));
  REQUIRE(job["state"] == "done");
  REQUIRE(job["result"]["state"] == "released");
  REQUIRE(h.engine().outputs().empty());
  REQUIRE(platform.state() == backends::fake::FakeTakeoverPlatform().state());

  bool told = false;
  for (const auto& e : h.events()) {
    if (e.value("method", "") == "event" && e["params"]["type"] == "ownership_changed") told = true;
  }
  h.run(10ms);
  for (const auto& e : h.events()) {
    if (e.value("method", "") == "event" && e["params"]["type"] == "ownership_changed") told = true;
  }
  REQUIRE(told);
}

TEST_CASE("a part that cannot be taken over is reported with what to do", "[api][ownership]") {
  backends::fake::MemoryStore store;
  backends::fake::FakeTakeoverPlatform platform;
  platform.state().service_installed = false;
  ownership::OwnershipCoordinator owner(platform, store);
  api::Services extra;
  extra.ownership = &owner;
  ApiHarness h(extra);
  const auto start = h.call("ownership.takeover");
  REQUIRE(kind(start) == "ok");
  h.server().run_pending();
  const auto status = h.call("ownership.get")["result"];
  REQUIRE(status["state"] == "owned");  // the cards were taken
  REQUIRE(status["problems"].size() == 1);
  REQUIRE(status["problems"][0].get<std::string>().find("not installed") != std::string::npos);
}

TEST_CASE("ownership commands without the service", "[api][ownership]") {
  ApiHarness h;
  const auto get = h.call("ownership.get");
  REQUIRE(kind(get) == "ok");
  REQUIRE(get["result"]["available"] == false);
  REQUIRE(kind(h.call("ownership.takeover")) == "unavailable");
  REQUIRE(kind(h.call("ownership.release")) == "unavailable");
  REQUIRE(kind(h.call("ownership.get", {{"x", 1}})) == "invalid_argument");
}

TEST_CASE("volume_04_the_desktops_volume_keys_set_the_group_volume_and_follow_it", "[api][volume]") {
  backends::fake::FakeDesktopVolume desk;
  api::Services extra;
  extra.desktop_volume = &desk;
  ApiHarness h(extra);
  desk.echo_all();  // the group's starting volume, shown on the desktop
  REQUIRE(desk.shown() == 1.0);

  // A volume key: the group follows, and every interface sees it in the state.
  desk.desktop_sets(0.4);
  h.server().run_pending();
  REQUIRE(h.engine().master_gain() == 0.4F);
  REQUIRE(std::abs(h.call("state.get")["result"]["engine"]["volume"].get<double>() - 0.4) < 1e-6);
  desk.desktop_sets(0.0);  // muted
  h.server().run_pending();
  REQUIRE(h.engine().master_gain() == 0.0F);

  // The group's volume set from an interface: the desktop shows it, and its echo changes nothing.
  REQUIRE(kind(h.call("group.set_volume", {{"gain", 0.7}})) == "ok");
  REQUIRE(h.call("group.set_volume", {{"gain", 0.8}})["result"]["gain"] == 0.8);
  REQUIRE(desk.shown() == 0.8);
  desk.echo_all();  // 0.7 then 0.8, late
  h.server().run_pending();
  REQUIRE(h.engine().master_gain() == 0.8F);
}

TEST_CASE("headphones_01_what_each_cards_jack_can_do_is_shown_and_the_doctor_offers_the_setup",
          "[api][ownership]") {
  backends::fake::MemoryStore store;
  backends::fake::FakeTakeoverPlatform platform;
  platform.state().headphones = {{"0", "needs_setup"}, {"1", "not_possible"}};
  ownership::OwnershipCoordinator owner(platform, store);
  REQUIRE(owner.take_over().ok());
  api::Services extra;
  extra.ownership = &owner;
  ApiHarness h(extra);
  const auto own = h.call("ownership.get")["result"];
  REQUIRE(own["headphones"].size() == 2);
  REQUIRE(own["headphones"][0]["card"] == "0");
  REQUIRE(own["headphones"][0]["split"] == "needs_setup");
  const auto findings = h.call("system.doctor")["result"]["findings"];
  int offers = 0;
  for (const auto& f : findings) {
    if (f["code"] == "output.headphones_can_split") {
      ++offers;
      REQUIRE(f["title"].get<std::string>().find("Sound card 0") != std::string::npos);
      REQUIRE(f["fix"].get<std::string>().find("setup_independent_headphones.sh") != std::string::npos);
    }
  }
  REQUIRE(offers == 1);  // card 1 cannot, so nothing is offered for it
}
