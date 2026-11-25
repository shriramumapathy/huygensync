#include <catch2/catch_test_macros.hpp>

#include "huysync/config/config_service.hpp"
#include "huysync/config/device_database.hpp"
#include "huysync/config/profile_store.hpp"

#include "fake/fake_file_picker.hpp"
#include "support/api_harness.hpp"
#include "support/temp_dir.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {

struct Persistence {
  explicit Persistence(const std::filesystem::path& root)
      : fs(config::make_std_filesystem()), store(*fs, root), profiles(store), db(store, wall), cfg(store) {
    REQUIRE(db.load().ok());
    REQUIRE(cfg.load().ok());
  }
  api::Services services() {
    api::Services s;
    s.profiles = &profiles;
    s.latencies = &db;
    s.config = &cfg;
    return s;
  }
  std::unique_ptr<config::FileSystem> fs;
  config::FileStore store;
  util::FakeWallClock wall;
  config::TomlProfileStore profiles;
  config::DeviceDatabase db;
  config::FileConfigService cfg;
};

struct Targets {
  std::map<std::string, std::pair<Duration, dsp::ChainParams>> outputs;
  Duration group_latency{};
};

Targets targets(engine::Engine& e) {
  Targets t;
  for (const auto& o : e.outputs()) t.outputs[o.id.str()] = {o.downstream_latency, o.params};
  t.group_latency = e.status().group_latency;
  return t;
}

}  // namespace

TEST_CASE("a saved group reloaded after a restart reproduces the same targets", "[api][config]") {
  TempDir dir;
  Targets before;
  {
    Persistence p(dir.path());
    ApiHarness h(p.services());
    REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}})) == "ok");
    REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}})) == "ok");
    REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk2"}})) == "ok");
    REQUIRE(ApiHarness::error_kind(h.call("output.set_latency", {{"id", "spk1"}, {"latency_ms", 140}})) ==
            "ok");
    REQUIRE(ApiHarness::error_kind(h.call("output.set_trim", {{"id", "spk0"}, {"trim_ms", 3}})) == "ok");
    REQUIRE(ApiHarness::error_kind(h.call("output.set_gain", {{"id", "spk1"}, {"gain", 0.4}})) == "ok");
    REQUIRE(ApiHarness::error_kind(h.call("output.set_route", {{"id", "spk2"}, {"route", "right"}})) == "ok");
    REQUIRE(ApiHarness::error_kind(h.call("engine.set_latency_mode", {{"mode", "safe"}})) == "ok");
    REQUIRE(ApiHarness::error_kind(h.call("group.set_volume", {{"gain", 0.7}})) == "ok");
    REQUIRE(ApiHarness::error_kind(h.call("group.save_profile", {{"name", "Home"}})) == "ok");
    before = targets(h.engine());
  }
  // "Restart": a new engine, API server and freshly loaded stores over the same directory.
  Persistence p(dir.path());
  ApiHarness h(p.services());
  REQUIRE(h.engine().outputs().empty());
  REQUIRE(ApiHarness::error_kind(h.call("group.load_profile", {{"name", "Home"}})) == "ok");
  const Targets after = targets(h.engine());
  REQUIRE(after.group_latency == before.group_latency);
  REQUIRE(after.outputs.size() == 3);
  for (const auto& [id, t] : before.outputs) {
    INFO(id);
    REQUIRE(after.outputs.at(id).first == t.first);
    REQUIRE(after.outputs.at(id).second == t.second);
  }
  REQUIRE(after.outputs.at("spk1").first == 140ms);
  REQUIRE(after.outputs.at("spk0").first == 3ms);
}

TEST_CASE("config.get and config.set persist and apply", "[api][config]") {
  TempDir dir;
  {
    Persistence p(dir.path());
    ApiHarness h(p.services());
    REQUIRE(h.call("config.get")["result"]["engine"]["latency_mode"] == "balanced");
    REQUIRE(ApiHarness::error_kind(
                h.call("config.set", {{"values", {{"engine", {{"latency_mode", "low"}}}}}})) == "ok");
    REQUIRE(h.engine().status().latency_mode == sync::LatencyMode::kLow);
    REQUIRE(ApiHarness::error_kind(h.call("config.set", {{"values", {{"engine", {{"latency_mode", 7}}}}}})) ==
            "invalid_argument");
    REQUIRE(ApiHarness::error_kind(h.call("config.set", {{"values", {{"secret", {{"x", 1}}}}}})) ==
            "invalid_argument");
    REQUIRE(ApiHarness::error_kind(h.call("config.set", {{"values", {{"api", {{"http_port", 99999}}}}}})) ==
            "out_of_range");
    // The group's kind is set through its own command or through config.set; both are saved and applied.
    REQUIRE(h.call("group.configure", {{"kind", "earphones"}})["result"]["kind"] == "earphones");
    REQUIRE(h.call("config.get")["result"]["group"]["kind"] == "earphones");
    REQUIRE(ApiHarness::error_kind(
                h.call("config.set", {{"values", {{"group", {{"auto_calibrate", false}}}}}})) == "ok");
    REQUIRE(h.call("engine.status")["result"]["group"]["auto_calibrate"] == false);
    REQUIRE(ApiHarness::error_kind(h.call("group.configure", {{"kind", "headset"}})) == "out_of_range");
  }
  Persistence p(dir.path());
  REQUIRE(p.cfg.current().group_kind == "earphones");
  ApiHarness again(p.services());  // a restarted daemon starts with the stored kind
  REQUIRE(again.call("engine.status")["result"]["group"]["kind"] == "earphones");
  REQUIRE(p.cfg.current().latency_mode == sync::LatencyMode::kLow);
  REQUIRE(p.cfg.current().http_port == 0);
}

namespace {

// Sources as on a desktop: system audio (loopback) is there to play.
class DesktopSources final : public api::SourceFactory {
 public:
  [[nodiscard]] std::vector<api::SourceKind> kinds() const override {
    return {{"tone", "a sine test tone"}, {"loopback", "system audio"}};
  }
  Result<std::unique_ptr<source::AudioSource>> create(std::string_view kind,
                                                      const api::Json& params) override {
    ++made;
    last = params;
    FakeSourceConfig c;
    c.name = std::string(kind);
    return std::unique_ptr<source::AudioSource>(std::make_unique<FakeSource>(c, clock));
  }
  util::FakeClock clock;
  int made = 0;
  api::Json last;
};

}  // namespace

TEST_CASE("the main zone starts playing the start source, loopback unless the owner chose", "[api][config]") {
  TempDir dir;
  DesktopSources sources;
  {
    Persistence p(dir.path());
    api::Services s = p.services();
    s.sources = &sources;
    ApiHarness h(s);
    auto st = h.call("state.get")["result"];
    REQUIRE(st["group"]["start_source"] == "loopback");
    REQUIRE(st["source"]["kind"] == "loopback");
    REQUIRE(sources.made == 1);
    REQUIRE(sources.last["label"] == "Main zone");  // the desktop lists the endpoint by the zone's name
    // The owner picks silence at start; it is saved.
    REQUIRE(h.call("group.configure", {{"start_source", "none"}})["result"]["start_source"] == "none");
    REQUIRE(ApiHarness::error_kind(h.call("group.configure", {{"start_source", "radio"}})) == "out_of_range");
  }
  {
    Persistence p(dir.path());
    api::Services s = p.services();
    s.sources = &sources;
    ApiHarness h(s);
    const auto st = h.call("state.get")["result"];
    REQUIRE(st["group"]["start_source"] == "none");
    REQUIRE(st["source"]["kind"] == "");
    REQUIRE(sources.made == 1);  // nothing started this time
  }
}

TEST_CASE("a start source this daemon does not have leaves the zone silent", "[api][config]") {
  ApiHarness h;  // the test sources have no loopback
  const auto st = h.call("state.get")["result"];
  REQUIRE(st["group"]["start_source"] == "loopback");
  REQUIRE(st["source"]["kind"] == "");
}

TEST_CASE("a file to play is picked with the desktop's own chooser", "[api][file]") {
  backends::fake::FakeFilePicker picker("/home/me/song.flac");
  api::Services s;
  s.file_picker = &picker;
  ApiHarness h(s);
  const auto r = h.call("source.pick_file");
  REQUIRE(ApiHarness::error_kind(r) == "ok");
  REQUIRE(r["result"]["path"] == "/home/me/song.flac");
  REQUIRE(picker.asked == 1);

  backends::fake::FakeFilePicker closed;  // the person closed the dialog
  api::Services s2;
  s2.file_picker = &closed;
  ApiHarness h2(s2);
  REQUIRE(ApiHarness::error_kind(h2.call("source.pick_file")) == "cancelled");

  ApiHarness none;  // no chooser on this computer: say so, and the path field is the way
  REQUIRE(ApiHarness::error_kind(none.call("source.pick_file")) == "unavailable");
}
