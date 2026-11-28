#include "huysync/config/config.hpp"

#include <catch2/catch_test_macros.hpp>

#include "huysync/config/config_service.hpp"
#include "huysync/config/paths.hpp"
#include "huysync/config/remote_store.hpp"

#include "support/temp_dir.hpp"

using namespace huysync;
using namespace huysync::config;

TEST_CASE("config round-trips through TOML", "[config]") {
  Config c;
  c.latency_mode = sync::LatencyMode::kCustom;
  c.latency_ms = 320.0;
  c.resampler_quality = dsp::ResamplerQuality::kBest;
  c.socket_path = "/run/user/1000/hs.sock";
  c.http_enabled = true;
  c.http_port = 8765;
  c.controller_kp = 0.8;
  c.group_kind = "earphones";
  c.auto_calibrate = false;
  c.auto_join = false;
  c.codec_policy = "auto";
  c.self_heal = true;
  c.lipsync_trim_ms = -12.5;
  c.mqtt_enabled = true;
  c.mqtt_host = "broker.lan";
  c.mqtt_port = 8883;
  c.mqtt_user = "ha";
  c.mqtt_node = "living_room";
  c.battery_warn = 25;
  c.battery_leave = 0;
  c.shortcuts = {{"web_night", "N"}, {"tui_mono", "O"}};
  c.names = {{"bluealsa:AA:BB:CC:DD:EE:FF", "Kitchen"}, {"alsa:hw:1,0", "Desk \"left\""}};
  const auto text = serialize_config(c);
  const auto back = parse_config(text);
  REQUIRE(back.ok());
  REQUIRE(*back == c);
  REQUIRE(parse_config("")->latency_mode == sync::LatencyMode::kBalanced);  // empty file: defaults
}

TEST_CASE("schema 1 configs are migrated", "[config]") {
  const auto c = parse_config("version = 1\n[audio]\nlatency = \"safe\"\nquality = \"fast\"\n");
  REQUIRE(c.ok());
  REQUIRE(c->latency_mode == sync::LatencyMode::kSafe);
  REQUIRE(c->resampler_quality == dsp::ResamplerQuality::kFast);
  REQUIRE(c->controller_kp == 1.0);
  REQUIRE(parse_config(serialize_config(*c))->latency_mode == sync::LatencyMode::kSafe);
  REQUIRE(parse_config("schema = 9\n").error().code == ErrorCode::kUnsupported);
}

TEST_CASE("corrupt, truncated and invalid configs are rejected with a clear error", "[config]") {
  const auto truncated = parse_config("schema = 2\n[engine]\nlatency_mode = \"bal");
  REQUIRE(truncated.error().code == ErrorCode::kCorrupt);
  REQUIRE(truncated.error().message.find("line") != std::string::npos);
  REQUIRE(parse_config("schema = 2\n[engine]\nlatency_mod = \"low\"\n").error().message.find("latency_mod") !=
          std::string::npos);
  REQUIRE(parse_config("schema = 2\n[engine]\nlatency_mode = 3\n").error().code == ErrorCode::kCorrupt);
  REQUIRE(parse_config("schema = 2\n[engine]\nlatency_mode = \"custom\"\n").error().code ==
          ErrorCode::kOutOfRange);
  REQUIRE(parse_config("schema = 2\n[api]\nhttp_port = 70000\n").error().code == ErrorCode::kOutOfRange);
  REQUIRE(parse_config("schema = 2\n[controller]\nkp = -1.0\n").error().code == ErrorCode::kOutOfRange);
  REQUIRE(parse_config("schema = 2\n[group]\nkind = \"headset\"\n").error().code ==
          ErrorCode::kInvalidArgument);
  REQUIRE(parse_config("schema = 2\n[group]\nauto_calibrate = \"yes\"\n").error().code ==
          ErrorCode::kCorrupt);
  // A file written before [group] existed still loads, with the defaults.
  const auto old = parse_config("schema = 2\n[engine]\nlatency_mode = \"low\"\n");
  REQUIRE(old.ok());
  REQUIRE(old->group_kind == "speakers");
  REQUIRE(old->auto_calibrate);
  REQUIRE(old->auto_join);
  // ... and so does one written before auto_join existed.
  const auto p3 = parse_config("schema = 2\n[group]\nkind = \"earphones\"\nauto_calibrate = false\n");
  REQUIRE(p3.ok());
  REQUIRE(p3->auto_join);
  REQUIRE(parse_config("schema = 2\n[group]\nauto_join = 1\n").error().code == ErrorCode::kCorrupt);
  // Written before codec_policy existed: codecs stay as they are.
  REQUIRE(p3->codec_policy == "fixed");
  REQUIRE_FALSE(p3->self_heal);         // off unless asked for
  REQUIRE(p3->lipsync_trim_ms == 0.0);  // no correction until a check or a nudge
  REQUIRE_FALSE(p3->mqtt_enabled);      // Home Assistant only when asked for
  REQUIRE_FALSE(parse_config("schema = 2\n[mqtt]\nenabled = true\n").ok());  // on with no host
  REQUIRE_FALSE(parse_config("schema = 2\n[mqtt]\nnode = \"a/#\"\n").ok());  // not a topic level
  REQUIRE_FALSE(parse_config("schema = 2\n[mqtt]\nport = 70000\n").ok());
  REQUIRE_FALSE(parse_config("schema = 2\n[mqtt]\npassword = \"x\"\n").ok());  // never in this file
  REQUIRE_FALSE(parse_config("schema = 2\n[group]\ncodec_policy = \"best\"\n").ok());
  REQUIRE(p3->battery_leave == 5);
  REQUIRE_FALSE(parse_config("schema = 2\n[group]\nbattery_low = 30\n").ok());  // above warn
  REQUIRE_FALSE(parse_config("schema = 2\n[group]\nbattery_warn = 101\n").ok());
  REQUIRE_FALSE(parse_config("schema = 2\n[shortcuts]\nweb_night = \"NN\"\n").ok());
  REQUIRE_FALSE(parse_config("schema = 2\n[shortcuts]\nnight = \"n\"\n").ok());
  REQUIRE_FALSE(parse_config("schema = 2\n[shortcuts]\nweb_night = 3\n").ok());
  REQUIRE_FALSE(parse_config("schema = 2\n[names]\n\"spk\" = \"\"\n").ok());  // a name is never empty
  REQUIRE_FALSE(parse_config("schema = 2\n[names]\n\"spk\" = 3\n").ok());
}

TEST_CASE("config service never overwrites a corrupt file and saves atomically", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  REQUIRE(store.write(kConfigKey, "schema = 2\n[engine\n").ok());
  FileConfigService svc(store);
  REQUIRE(svc.load().error().code == ErrorCode::kCorrupt);
  REQUIRE(svc.current() == Config{});                           // defaults in memory
  REQUIRE(*store.read(kConfigKey) == "schema = 2\n[engine\n");  // the file is untouched
  // A bad set changes nothing.
  REQUIRE_FALSE(svc.set(api::Json{{"engine", {{"latency_mode", "warp"}}}}).ok());
  REQUIRE_FALSE(svc.set(api::Json{{"engine", {{"nope", 1}}}}).ok());
  REQUIRE(*store.read(kConfigKey) == "schema = 2\n[engine\n");
  // A good set replaces it.
  auto r = svc.set(api::Json{{"engine", {{"latency_mode", "custom"}, {"latency_ms", 400}}}});
  REQUIRE(r.ok());
  FileConfigService again(store);
  REQUIRE(again.load().ok());
  REQUIRE(again.current().latency_mode == sync::LatencyMode::kCustom);
  REQUIRE(*again.current().latency_ms == 400.0);
  REQUIRE(
      again.set(api::Json{{"engine", {{"latency_mode", "low"}}}}).ok());  // leaving custom drops latency_ms
  REQUIRE_FALSE(again.current().latency_ms.has_value());
}

TEST_CASE("config service keeps renamed outputs and forgets one renamed back", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  FileConfigService svc(store);
  REQUIRE(svc.set(api::Json{{"names", {{"bluealsa:AA:BB:CC:DD:EE:FF", "Kitchen"}, {"spk1", "Desk"}}}}).ok());
  FileConfigService again(store);
  REQUIRE(again.load().ok());
  REQUIRE(again.current().names.at("bluealsa:AA:BB:CC:DD:EE:FF") == "Kitchen");
  REQUIRE(again.set(api::Json{{"names", {{"spk1", ""}}}}).ok());  // empty: its own name again
  REQUIRE_FALSE(again.current().names.contains("spk1"));
  REQUIRE(again.current().names.size() == 1);
  REQUIRE_FALSE(again.set(api::Json{{"names", {{"spk2", std::string(65, 'x')}}}}).ok());
}

TEST_CASE("XDG paths follow the environment", "[config]") {
  auto env = [](std::map<std::string, std::string> m) {
    return [m](std::string_view k) -> std::optional<std::string> {
      const auto it = m.find(std::string(k));
      return it == m.end() ? std::nullopt : std::optional<std::string>(it->second);
    };
  };
  auto p = make_xdg_paths(env({{"HOME", "/home/u"}}));
  REQUIRE(p.ok());
  REQUIRE((*p)->config_dir() == "/home/u/.config/huysync");
  REQUIRE((*p)->state_dir() == "/home/u/.local/state/huysync");
  REQUIRE((*p)->system_config_dir() == "/etc/huysync");
  REQUIRE((*p)->runtime_dir() == "/home/u/.local/state/huysync");
  auto q = make_xdg_paths(env({{"HOME", "/home/u"},
                               {"XDG_CONFIG_HOME", "/cfg"},
                               {"XDG_STATE_HOME", "relative/ignored"},
                               {"XDG_RUNTIME_DIR", "/run/user/1000"}}));
  REQUIRE((*q)->config_dir() == "/cfg/huysync");
  REQUIRE((*q)->state_dir() == "/home/u/.local/state/huysync");
  REQUIRE((*q)->runtime_dir() == "/run/user/1000");
  REQUIRE_FALSE(make_xdg_paths(env({})).ok());
  auto w = make_windows_paths(env({{"APPDATA", "C:/Users/u/AppData/Roaming"}, {"LOCALAPPDATA", "C:/L"}}));
  REQUIRE(w.ok());
  REQUIRE((*w)->config_dir() == std::filesystem::path("C:/Users/u/AppData/Roaming") / "HuygenSync");
  // The mpv and VLC add-ons read %LOCALAPPDATA%\HuygenSync\huysync\lipsync.json: the daemon writes it
  // in "huysync" next to its socket, which sits in this directory.
  REQUIRE((*w)->runtime_dir() == std::filesystem::path("C:/L") / "HuygenSync");
}

TEST_CASE("remote devices keep their guest scope and end across a restart", "[config][remote]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  TomlRemoteStore remotes(store);
  REQUIRE(remotes
              .save({{"0000abcd", "Pixel", std::string(64, '1'), 10, "", 0},
                     {"0000beef", "Anna", std::string(64, '2'), 20, "listener:hp-1", 7230}})
              .ok());
  const auto back = remotes.load();
  REQUIRE(back.size() == 2);
  REQUIRE(back[0].scope.empty());
  REQUIRE(back[0].expires_at == 0);
  REQUIRE(back[1].scope == "listener:hp-1");
  REQUIRE(back[1].expires_at == 7230);
  // A file from before guests (P10) loads as paired phones.
  REQUIRE(store
              .write(TomlRemoteStore::kKey,
                     "schema = 1\n[[device]]\nid = \"0000abcd\"\nname = \"Pixel\"\n"
                     "token_sha256 = \"" +
                         std::string(64, '1') + "\"\npaired_at = 10\n")
              .ok());
  REQUIRE(remotes.load().at(0).scope.empty());
}
