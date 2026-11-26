#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <semaphore>
#include <thread>
#include <vector>

#if !defined(_WIN32)
#include <pthread.h>
#endif

#include "huysync/util/fake_clock.hpp"

#include "cli.hpp"
#include "logger.hpp"
#include "options.hpp"
#include "realtime.hpp"
#include "render.hpp"

using namespace huysync;

namespace {
template <typename F>
auto parse(F f, std::vector<std::string_view> v) {
  return f(std::span<const std::string_view>(v));
}
}  // namespace

TEST_CASE("daemon options parse and reject", "[apps]") {
  auto o = parse(daemon::parse_options,
                 {"--backend", "fake", "--fake-devices", "5", "--socket", "/tmp/x.sock", "--http"});
  REQUIRE(o.ok());
  REQUIRE(o->backend == "fake");
  REQUIRE(o->fake_devices == 5);
  REQUIRE(o->http);
  REQUIRE(o->http_port == 0);
  REQUIRE(parse(daemon::parse_options, {"--http", "8080"})->http_port == 8080);
  REQUIRE_FALSE(parse(daemon::parse_options, {"--backend", "oss"}).ok());
  // The daemon owns its outputs; a sound server is not an output backend any more.
  REQUIRE_FALSE(parse(daemon::parse_options, {"--backend", "pipewire"}).ok());
  auto owned =
      parse(daemon::parse_options, {"--backend", "owned", "--no-takeover", "--capture-device", "hw:0,0"});
  REQUIRE(owned.ok());
  REQUIRE_FALSE(owned->takeover);
  REQUIRE(owned->capture_device == "hw:0,0");
  REQUIRE(parse(daemon::parse_options, {})->takeover);
  REQUIRE(parse(daemon::parse_options, {"--release"})->release_only);
  REQUIRE_FALSE(parse(daemon::parse_options, {"--capture-device", "x;y"}).ok());
  REQUIRE_FALSE(parse(daemon::parse_options, {"--fake-devices", "99"}).ok());
  REQUIRE_FALSE(parse(daemon::parse_options, {"--socket"}).ok());
  REQUIRE_FALSE(parse(daemon::parse_options, {"--frob"}).ok());
  // Windows (W4): WASAPI by name, and exclusive mode only when asked for.
  REQUIRE(parse(daemon::parse_options, {"--backend", "wasapi"})->backend == "wasapi");
  REQUIRE_FALSE(parse(daemon::parse_options, {})->wasapi_exclusive);
  REQUIRE(parse(daemon::parse_options, {"--wasapi-exclusive"})->wasapi_exclusive);
}

TEST_CASE("CLI commands map to API requests", "[apps]") {
  auto cmd = [](std::vector<std::string_view> v) {
    return ctl::parse_command(std::span<const std::string_view>(v));
  };
  REQUIRE(cmd({"status"})->method == "engine.status");
  auto add = cmd({"group", "add", "fake-0", "120"});
  REQUIRE(add->method == "group.add");
  REQUIRE(add->params["latency_ms"] == 120.0);
  REQUIRE_FALSE(add->params.contains("calibrate"));
  auto no_cal = cmd({"group", "add", "fake-0", "--no-calibrate"});
  REQUIRE(no_cal->params["calibrate"] == false);
  REQUIRE_FALSE(no_cal->params.contains("latency_ms"));
  REQUIRE(cmd({"group", "add", "fake-0", "120", "--no-calibrate"})->params["latency_ms"] == 120.0);
  REQUIRE_FALSE(cmd({"group", "add", "fake-0", "120", "130"}).ok());
  auto kind = cmd({"group", "kind", "earphones"});
  REQUIRE(kind->method == "group.configure");
  REQUIRE(kind->params["kind"] == "earphones");
  REQUIRE(cmd({"group", "auto-calibrate", "off"})->params["auto_calibrate"] == false);
  REQUIRE_FALSE(cmd({"group", "auto-calibrate", "maybe"}).ok());
  REQUIRE(cmd({"group", "auto-join", "off"})->params["auto_join"] == false);
  REQUIRE(cmd({"group", "codecs", "auto"})->params["codec_policy"] == "auto");
  REQUIRE(cmd({"group", "start-source", "none"})->params["start_source"] == "none");
  REQUIRE(cmd({"watch", "open", "/films/a.mkv"})->params["path"] == "/films/a.mkv");
  REQUIRE(cmd({"watch", "seek", "90.5"})->params["s"] == 90.5);
  REQUIRE(cmd({"watch", "show-on", "cast:abc"})->method == "watch.show_on");
  REQUIRE(cmd({"watch", "delay", "40"})->method == "watch.picture_delay");
  REQUIRE(cmd({"watch", "pause"})->method == "watch.pause");
  REQUIRE_FALSE(cmd({"watch", "seek", "-3"}).ok());
  REQUIRE_FALSE(cmd({"watch", "dance"}).ok());
  REQUIRE_FALSE(cmd({"group", "start-source", "radio"}).ok());
  // Hearing and dialogue (part 3, P17).
  REQUIRE(cmd({"voice", "dialogue", "on", "0.7"})->params["amount"] == 0.7);
  REQUIRE(cmd({"voice", "mono", "off"})->params["mono"] == false);
  REQUIRE_FALSE(cmd({"voice", "dialogue", "off", "0.7"}).ok());
  const auto tone = cmd({"hearing", "tone", "spk0", "1000", "-50", "left", "400"});
  REQUIRE(tone->method == "hearing.tone");
  REQUIRE(tone->params["ear"] == "left");
  REQUIRE(tone->params["ms"] == 400.0);
  REQUIRE_FALSE(cmd({"hearing", "tone", "spk0", "1000", "-50", "middle"}).ok());
  const auto save = cmd({"hearing", "save", "dad", "500:-70", "2000:-60", "4000:-50"});
  REQUIRE(save->params["points"].size() == 3);
  REQUIRE(save->params["points"][2]["level_db"] == -50.0);
  REQUIRE_FALSE(cmd({"hearing", "save", "dad", "500-70"}).ok());
  REQUIRE(cmd({"output", "hearing", "spk0", "off"})->params["off"] == true);
  REQUIRE(cmd({"output", "hearing", "spk0", "dad"})->params["profile"] == "dad");
  // Shortcuts (P18).
  REQUIRE(cmd({"shortcuts"})->method == "shortcuts.get");
  REQUIRE(cmd({"shortcuts", "set", "web", "night", "N"})->params["key"] == "N");
  REQUIRE(cmd({"shortcuts", "reset", "tui"})->params["ui"] == "tui");
  REQUIRE_FALSE(cmd({"shortcuts", "set", "phone", "night", "N"}).ok());
  const auto keys = ctl::render("shortcuts.get", api::Json{{"actions",
                                                            {api::Json{{"id", "night"},
                                                                       {"label", "Night mode"},
                                                                       {"web", "N"},
                                                                       {"default_web", "n"},
                                                                       {"tui", "n"},
                                                                       {"default_tui", "n"}}}}});
  REQUIRE(keys.find("N *") != std::string::npos);
  const auto profiles =
      ctl::render("hearing.list",
                  api::Json{{"profiles",
                             {api::Json{{"name", "dad"},
                                        {"points", {1, 2, 3}},
                                        {"bands", {api::Json{{"frequency_hz", 4000}, {"gain_db", 10}}}}}}}});
  REQUIRE(profiles.find("4000 Hz +10.0 dB") != std::string::npos);
  REQUIRE_FALSE(cmd({"group", "codecs", "best"}).ok());
  REQUIRE(cmd({"group", "auto-join", "on"})->method == "group.configure");
  REQUIRE_FALSE(cmd({"group", "auto-join"}).ok());
  // Scenes and dynamics (P5).
  REQUIRE(cmd({"scene", "list"})->method == "scene.list");
  REQUIRE(cmd({"scene", "save", "Movie"})->params["name"] == "Movie");
  const auto apply = cmd({"scene", "apply", "Movie", "500"});
  REQUIRE(apply->method == "scene.apply");
  REQUIRE(apply->params["crossfade_ms"] == 500.0);
  REQUIRE(cmd({"scene", "schedule", "Movie", "20:30"})->params["at"] == "20:30");
  REQUIRE(cmd({"scene", "schedule", "Movie", "off"})->params["at"] == "");
  REQUIRE_FALSE(cmd({"scene", "apply"}).ok());
  REQUIRE(cmd({"night", "on"})->params["on"] == true);
  REQUIRE_FALSE(cmd({"night", "maybe"}).ok());
  const auto comp = cmd({"compressor", "threshold=-20", "ratio=3"});
  REQUIRE(comp->method == "group.set_compressor");
  REQUIRE(comp->params["threshold_db"] == -20.0);
  REQUIRE(comp->params["ratio"] == 3.0);
  REQUIRE(cmd({"compressor", "off"})->params["enabled"] == false);
  REQUIRE_FALSE(cmd({"compressor", "loud=1"}).ok());
  REQUIRE(cmd({"loudness", "on", "-16"})->params["target_lufs"] == -16.0);
  REQUIRE(cmd({"loudness", "off"})->params["enabled"] == false);
  REQUIRE(cmd({"sleep", "30"})->params["minutes"] == 30.0);
  REQUIRE(cmd({"sleep", "off"})->params["minutes"] == 0);
  REQUIRE_FALSE(cmd({"sleep", "soon"}).ok());
  REQUIRE(cmd({"source", "stop"})->method == "source.stop");
  const auto mixed = cmd({"source", "mix", "loopback", "capture:0.5", "--duck", "1"});
  REQUIRE(mixed->method == "source.select");
  REQUIRE(mixed->params["kind"] == "mix");
  REQUIRE(mixed->params["params"]["sources"] ==
          api::Json::array({api::Json{{"kind", "loopback"}}, api::Json{{"kind", "capture"}, {"gain", 0.5}}}));
  REQUIRE(mixed->params["params"]["duck"]["voice"] == 1);
  REQUIRE_FALSE(cmd({"source", "mix"}).ok());
  REQUIRE_FALSE(cmd({"source", "mix", "tone:loud"}).ok());
  REQUIRE(cmd({"source", "mix-gain", "1", "0.25"})->params["index"] == 1);
  REQUIRE_FALSE(cmd({"source", "mix-gain", "1.5", "1"}).ok());
  REQUIRE(cmd({"doctor"})->method == "system.doctor");
  REQUIRE(cmd({"ui", "--theme", "sand"})->theme == "sand");
  REQUIRE(cmd({"remote"})->method == "remote.status");
  const auto invite = cmd({"remote", "invite", "listener", "bluealsa:AA:BB:CC:DD:EE:01", "3"});
  REQUIRE(invite->method == "remote.invite");
  REQUIRE(invite->params["output"] == "bluealsa:AA:BB:CC:DD:EE:01");
  REQUIRE(invite->params["hours"] == 3.0);
  REQUIRE(cmd({"remote", "invite", "speaker"})->params["kind"] == "speaker");
  REQUIRE_FALSE(cmd({"remote", "invite", "listener"}).ok());
  const auto link =
      ctl::render("remote.invite", api::Json{{"id", "0000beef"},
                                             {"name", "Anna"},
                                             {"scope", "listener:hp-1"},
                                             {"expires_at", 0},
                                             {"links", {"https://192.168.1.20:7480/#guest=abc"}}});
  REQUIRE(link.find("#guest=abc") != std::string::npos);
  REQUIRE(link.find("remote revoke 0000beef") != std::string::npos);
  const auto https =
      ctl::render("remote.status", api::Json{{"available", true},
                                             {"enabled", true},
                                             {"https", true},
                                             {"urls", {"https://192.168.1.20:7480/"}},
                                             {"setup_urls", {"http://192.168.1.20:7480/setup"}},
                                             {"fingerprint", "AB:CD"}});
  REQUIRE(https.find("listening (HTTPS)") != std::string::npos);
  REQUIRE(https.find("http://192.168.1.20:7480/setup") != std::string::npos);
  REQUIRE(https.find("AB:CD") != std::string::npos);
  REQUIRE(cmd({"remote", "pair"})->method == "remote.pair");
  REQUIRE(cmd({"remote", "revoke", "ab12cd34"})->params["id"] == "ab12cd34");
  REQUIRE_FALSE(cmd({"remote", "frob"}).ok());
  {
    const std::string paired = ctl::render("remote.pair", api::Json{{"available", true},
                                                                    {"code", "K7Q2MX9P"},
                                                                    {"expires_in_s", 300},
                                                                    {"urls", {"http://192.168.1.20:7480/"}}});
    REQUIRE(paired.find("Pairing code: K7Q2MX9P") != std::string::npos);
    REQUIRE(paired.find("http://192.168.1.20:7480/#pair=K7Q2MX9P") != std::string::npos);
    REQUIRE(ctl::render("remote.status", api::Json{{"available", false}}).find("--remote") !=
            std::string::npos);
  }
  REQUIRE(cmd({"ui"})->theme.empty());
  REQUIRE_FALSE(cmd({"ui", "--theme", "plaid"}).ok());
  REQUIRE(cmd({"zone", "list"})->method == "zone.list");
  REQUIRE(cmd({"zone", "create", "kitchen"})->params["name"] == "kitchen");
  REQUIRE(cmd({"zone", "remove", "kitchen"})->method == "zone.remove");
  REQUIRE_FALSE(cmd({"zone"}).ok());
  {
    std::size_t first = 0;
    const std::vector<std::string_view> a{"--zone", "kitchen", "status"};
    const auto g = ctl::parse_globals(a, first);
    REQUIRE(g->zone == "kitchen");
    REQUIRE(first == 2);
    const std::vector<std::string_view> bad{"--zone", "Kitchen!", "status"};
    REQUIRE_FALSE(ctl::parse_globals(bad, first));
  }
  REQUIRE(ctl::render("zone.list", api::Json{{"zones",
                                              {api::Json{{"name", "kitchen"},
                                                         {"members", {"spk2"}},
                                                         {"source", "loopback"},
                                                         {"playing", true}}}}})
              .find("kitchen         loopback                  1\n    spk2\n") != std::string::npos);
  {
    const std::string sources = ctl::render(
        "source.list", api::Json{{"current", "capture:HuygenSync"},
                                 {"active", true},
                                 {"kinds", {api::Json{{"kind", "tone"}}, api::Json{{"kind", "mix"}}}}});
    REQUIRE(sources.find("current: capture:HuygenSync (playing)") != std::string::npos);
    REQUIRE(sources.find("kinds: tone, mix") != std::string::npos);
    REQUIRE(sources.find('{') == std::string::npos);  // no raw JSON
  }
  REQUIRE(ctl::render("engine.status", api::Json{{"running", true}, {"lipsync_ms", 263.0}})
              .find("lip-sync:       video players are told 263 ms") != std::string::npos);
  REQUIRE_FALSE(cmd({"doctor", "now"}).ok());
  REQUIRE(ctl::render("system.doctor", api::Json{{"ok", true}, {"findings", api::Json::array()}})
              .starts_with("Nothing wrong"));
  const auto absent = ctl::render("system.doctor", ctl::daemon_absent("/run/x.sock", "no such file"));
  REQUIRE(absent.find("✗ error") != std::string::npos);
  REQUIRE(absent.find("systemctl --user start huysyncd") != std::string::npos);
  REQUIRE(absent.find("[daemon.not_running]") != std::string::npos);
  REQUIRE(cmd({"room"})->method == "room.measure");
  REQUIRE(cmd({"room", "--wait"})->wait_for_job);
  REQUIRE(cmd({"room", "--phone", "--wait"})->params["mic"] == "phone");
  REQUIRE(cmd({"calibrate", "--phone"})->params["mic"] == "phone");
  REQUIRE(cmd({"group", "heal", "on"})->params["self_heal"] == true);
  REQUIRE(cmd({"lipsync", "trim", "-12.5"})->params["trim_ms"] == -12.5);
  REQUIRE(cmd({"receivers"})->method == "receivers.list");
  REQUIRE(cmd({"rename", "spk0", "Kitchen"})->method == "device.rename");
  REQUIRE(cmd({"rename", "spk0", "Kitchen"})->params["name"] == "Kitchen");
  REQUIRE_FALSE(cmd({"rename", "spk0"}));
  REQUIRE(cmd({"mqtt"})->method == "mqtt.status");
  REQUIRE(cmd({"lipsync", "check", R"({"video":[],"audio":[]})"})->method == "lipsync.check");
  REQUIRE_FALSE(cmd({"lipsync", "check", "not json"}));
  REQUIRE(cmd({"group", "heal", "off"})->params["self_heal"] == false);
  REQUIRE_FALSE(cmd({"calibrate"})->params.contains("mic"));
  REQUIRE(cmd({"room", "apply"})->method == "room.apply");
  REQUIRE(cmd({"room", "undo"})->method == "room.undo");
  REQUIRE(cmd({"room", "show"})->method == "room.proposal");
  REQUIRE_FALSE(cmd({"room", "now"}).ok());
  const auto room =
      ctl::render("room.proposal",
                  api::Json{{"devices",
                             {api::Json{{"id", "spk0"},
                                        {"ok", true},
                                        {"deviation_before_db", 7.3},
                                        {"deviation_after_db", 0.4},
                                        {"gain_db", -3.5},
                                        {"eq", api::Json::array({api::Json::object(), api::Json::object()})}},
                              api::Json{{"id", "spk1"}, {"ok", false}, {"reason", "no sweep heard"}}}}});
  REQUIRE(room.find("±7.3 dB") != std::string::npos);
  REQUIRE(room.find("±0.4 dB") != std::string::npos);
  REQUIRE(room.find("not measured: no sweep heard") != std::string::npos);
  const auto scenes =
      ctl::render("scene.list", api::Json{{"scenes", {api::Json{{"name", "Night"}, {"at", "22:00"}}}},
                                          {"current", "Night"},
                                          {"crossfading", true}});
  REQUIRE(scenes.find("22:00") != std::string::npos);
  REQUIRE(scenes.find("current: Night (crossfading)") != std::string::npos);
  REQUIRE(ctl::render("group.sleep", api::Json{{"minutes", 0}}) == "sleep timer off");
  auto sel = cmd({"source", "select", "tone", "frequency=440", "amplitude=0.1"});
  REQUIRE(sel->params["params"]["frequency"] == 440.0);
  auto mute = cmd({"output", "mute", "x", "on"});
  REQUIRE(mute->params["muted"] == true);
  REQUIRE(cmd({"calibrate", "cancel", "7"})->method == "calibration.cancel");
  REQUIRE(cmd({"calibrate", "cancel", "7"})->params["job"] == 7);
  REQUIRE(cmd({"codec", "bt-1", "aac"})->method == "device.set_codec");
  REQUIRE(cmd({"codec", "bt-1", "aac"})->params["codec"] == "aac");
  REQUIRE_FALSE(cmd({"codec", "bt-1"}).ok());
  REQUIRE(cmd({"forget", "AA:BB"})->method == "device.forget");
  REQUIRE(cmd({"release", "--no-wait"})->method == "ownership.release");
  auto cal = cmd({"calibrate", "a", "b", "--wait"});
  REQUIRE(cal->wait_for_job);
  REQUIRE(cal->params["devices"].size() == 2);
  auto cfg = cmd({"config", "set", "engine.latency_mode=safe", "api.http=true"});
  REQUIRE(cfg->params["values"]["engine"]["latency_mode"] == "safe");
  REQUIRE(cfg->params["values"]["api"]["http"] == true);
  REQUIRE(cmd({"pair", "AA:BB:CC:DD:EE:FF"})->method == "device.pair");
  // Bluetooth and ownership commands wait for their job unless told not to (the result used to be lost).
  REQUIRE(cmd({"connect", "AA:BB:CC:DD:EE:FF"})->wait_for_job);
  const auto quiet = cmd({"connect", "AA:BB:CC:DD:EE:FF", "--no-wait"});
  REQUIRE(quiet.ok());
  REQUIRE_FALSE(quiet->wait_for_job);
  REQUIRE(quiet->params["address"] == "AA:BB:CC:DD:EE:FF");
  REQUIRE_FALSE(cmd({"connect"}).ok());
  REQUIRE_FALSE(cmd({"connect", "--no-wait"}).ok());
  REQUIRE(cmd({"ownership"})->method == "ownership.get");
  REQUIRE(cmd({"jack"})->method == "ownership.get");
  REQUIRE(cmd({"jack", "headphones"})->method == "ownership.set_jack_route");
  REQUIRE(cmd({"jack", "headphones"})->params["route"] == "headphones");
  REQUIRE(ctl::render("ownership.set_jack_route",
                      api::Json{{"available", true}, {"state", "owned"}, {"jack_route", "speakers"}})
              .find("jack:     speakers") != std::string::npos);
  const auto hp = ctl::render(
      "ownership.get",
      api::Json{
          {"available", true},
          {"state", "owned"},
          {"headphones", {{{"card", "0"}, {"split", "needs_setup"}}, {{"card", "1"}, {"split", "ready"}}}}});
  REQUIRE(hp.find("card 0   headphones can be an output of their own: sudo") != std::string::npos);
  REQUIRE(hp.find("card 1   headphones are an output of their own") != std::string::npos);
  REQUIRE(cmd({"state"})->method == "state.get");
  REQUIRE_FALSE(cmd({"state", "now"}).ok());
  REQUIRE(cmd({"api-schema"})->method == "api.schema");
  REQUIRE(cmd({"api-schema"})->params.empty());
  REQUIRE(cmd({"api-schema", "--markdown"})->params["format"] == "markdown");
  REQUIRE_FALSE(cmd({"api-schema", "--yaml"}).ok());
  REQUIRE(ctl::render("api.schema", api::Json{{"markdown", "# API\n"}}) == "# API\n");
  REQUIRE(cmd({"takeover"})->method == "ownership.takeover");
  REQUIRE(cmd({"takeover"})->wait_for_job);
  REQUIRE(cmd({"release", "--no-wait"})->method == "ownership.release");
  REQUIRE_FALSE(cmd({"release", "--no-wait"})->wait_for_job);
  REQUIRE_FALSE(cmd({"release", "now"}).ok());
  const auto owned = ctl::render("ownership.get", api::Json{{"available", true},
                                                            {"state", "owned"},
                                                            {"held", {"sound card 0"}},
                                                            {"problems", {"BlueALSA is not installed"}}});
  REQUIRE(owned.find("held by HuygenSync") != std::string::npos);
  REQUIRE(owned.find("sound card 0") != std::string::npos);
  REQUIRE(owned.find("problem  BlueALSA is not installed") != std::string::npos);
  const api::Json group{{"kind", "speakers"},
                        {"auto_calibrate", true},
                        {"sync",
                         {{"verdict", "out_of_sync"},
                          {"skew_ms", 12.5},
                          {"playing", 2},
                          {"members", 2},
                          {"basis", "assumed"},
                          {"target_ms", 10.0}}}};
  const auto frame = ctl::render_dashboard(api::Json{{"engine", api::Json::object()}, {"group", group}});
  REQUIRE(frame.find("12.50 ms apart, OUT OF SYNC (target 10 ms; 2 of 2 playing)") != std::string::npos);
  REQUIRE(frame.find("assumed for at least one output") != std::string::npos);
  REQUIRE(frame.find("auto-join") == std::string::npos);  // an older daemon says nothing about it
  const auto joined = ctl::render("group.configure", api::Json{{"kind", "speakers"},
                                                               {"auto_join", false},
                                                               {"codec_policy", "auto"},
                                                               {"sync", {{"verdict", "idle"}}}});
  REQUIRE(joined.find("off: outputs that appear are only announced") != std::string::npos);
  REQUIRE(joined.find("auto: chosen so the group fits the radio") != std::string::npos);
  const auto devices =
      ctl::render("device.list", api::Json{{"outputs",
                                            {api::Json{{"id", "bluealsa:AA:BB:CC:DD:EE:07"},
                                                       {"kind", "bluetooth"},
                                                       {"backend", "bluealsa"},
                                                       {"name", "Patio"},
                                                       {"in_group", false},
                                                       {"known", true},
                                                       {"battery", 35},
                                                       {"codec", "aac\x1b[2J"},
                                                       {"codecs", {"sbc", "aac\x1b[2J", "ldac"}}}}},
                                           {"bluetooth",
                                            {api::Json{{"address", "AA:BB:CC:DD:EE:08"},
                                                       {"name", "Mouse"},
                                                       {"paired", true},
                                                       {"connected", true},
                                                       {"rssi", -61},
                                                       {"audio_sink", false}}}}});
  REQUIRE(devices.find("known    35%") != std::string::npos);
  REQUIRE(devices.find("-61 dBm") != std::string::npos);
  REQUIRE(devices.find("aac[2J (sbc ldac)") != std::string::npos);  // the codec now, then the choices
  REQUIRE(devices.find('\x1b') == std::string::npos);
  REQUIRE(devices.find("(not a speaker)") != std::string::npos);
  const auto listed = ctl::render("group.list", api::Json{{"members",
                                                           {api::Json{{"id", "spk0"},
                                                                      {"state", "lost"},
                                                                      {"xruns", 2},
                                                                      {"battery", 12},
                                                                      {"battery_minutes_left", 41},
                                                                      {"health", {{"rating", "poor"}}}}}}});
  REQUIRE(listed.find("poor  12% (41 min)") != std::string::npos);
  const auto added = ctl::render(
      "group.add", api::Json{{"id", "spk0"}, {"state", "priming"}, {"calibration", {{"job", 3}}}});
  REQUIRE(added.find("calibration: started as job 3") != std::string::npos);
  REQUIRE(cmd({"top", "--once"})->kind == ctl::Command::Kind::kTop);
  REQUIRE(cmd({"call", "engine.status", "{}"})->method == "engine.status");
  REQUIRE_FALSE(cmd({"output", "gain", "x", "loud"}).ok());
  // The mixer (part 2, P2).
  const auto matrix = cmd({"output", "matrix", "x", "1", "0.5", "0", "-1"});
  REQUIRE(matrix->method == "output.set_matrix");
  REQUIRE(matrix->params["ll"] == 1.0);
  REQUIRE(matrix->params["lr"] == 0.5);
  REQUIRE(matrix->params["rl"] == 0.0);
  REQUIRE(matrix->params["rr"] == -1.0);
  REQUIRE_FALSE(cmd({"output", "matrix", "x", "1", "0", "0"}).ok());
  REQUIRE_FALSE(cmd({"output", "matrix", "x", "1", "0", "0", "loud"}).ok());
  const auto balance = cmd({"output", "balance", "x", "-0.3"});
  REQUIRE(balance->method == "output.set_balance");
  REQUIRE(balance->params["balance"] == -0.3);
  const auto polarity = cmd({"output", "polarity", "x", "inverted"});
  REQUIRE(polarity->method == "output.set_polarity");
  REQUIRE(polarity->params["inverted"] == true);
  REQUIRE(cmd({"output", "polarity", "x", "normal"})->params["inverted"] == false);
  REQUIRE_FALSE(cmd({"output", "polarity", "x", "sideways"}).ok());
  const auto solo = cmd({"output", "solo", "x", "on"});
  REQUIRE(solo->method == "output.solo");
  REQUIRE(solo->params["solo"] == true);
  REQUIRE_FALSE(cmd({"output", "solo", "x"}).ok());
  REQUIRE(cmd({"ui"})->kind == ctl::Command::Kind::kUi);
  REQUIRE_FALSE(cmd({"ui", "extra"}).ok());
  REQUIRE_FALSE(cmd({"output", "mute", "x", "maybe"}).ok());
  REQUIRE_FALSE(cmd({"group", "add"}).ok());
  REQUIRE_FALSE(cmd({"frobnicate"}).ok());
  REQUIRE_FALSE(cmd({"call", "x", "[1]"}).ok());
  std::size_t first = 0;
  std::vector<std::string_view> g{"--json", "--socket", "/s", "status"};
  REQUIRE(ctl::parse_globals(std::span<const std::string_view>(g), first)->json);
  REQUIRE(first == 3);
}

TEST_CASE("log lines are structured and escaped", "[apps]") {
  const auto line =
      daemon::Logger::format(100, daemon::Level::kWarn, "device lost", {{"name", "Evil \"x\"\n"}}, false);
  REQUIRE(line == "time=100 level=warn msg=\"device lost\" name=\"Evil \\\"x\\\"\\x0a\"\n");
  REQUIRE(daemon::Logger::format(1, daemon::Level::kError, "x", {}, true).starts_with("<3>"));
}

TEST_CASE("CLI frequency commands map to API requests", "[apps][frequency]") {
  using api::Json;
  auto cmd = [](std::vector<std::string_view> v) {
    return ctl::parse_command(std::span<const std::string_view>(v));
  };
  const auto x = cmd({"output", "crossover", "spk", "hp=80", "slope=48"});
  REQUIRE(x->method == "output.set_crossover");
  REQUIRE(x->params == Json{{"id", "spk"}, {"high_pass_hz", 80.0}, {"slope_db", 48}});
  REQUIRE(cmd({"output", "crossover", "spk", "lp=120.5"})->params["low_pass_hz"] == 120.5);
  REQUIRE(cmd({"output", "crossover", "spk", "off"})->params ==
          Json{{"id", "spk"}, {"high_pass_hz", 0.0}, {"low_pass_hz", 0.0}});
  for (const auto& bad : {"hp", "hp=low", "mid=500", "slope=24.5", "80"}) {
    REQUIRE_FALSE(cmd({"output", "crossover", "spk", bad}).ok());
  }
  REQUIRE_FALSE(cmd({"output", "crossover", "spk"}).ok());

  const auto role = cmd({"output", "role", "spk", "sub", "90"});
  REQUIRE(role->method == "output.set_role");
  REQUIRE(role->params == Json{{"id", "spk"}, {"role", "sub"}, {"crossover_hz", 90.0}});
  REQUIRE(cmd({"output", "role", "spk", "left", "--with-sub"})->params ==
          Json{{"id", "spk"}, {"role", "left"}, {"with_sub", true}});
  REQUIRE_FALSE(cmd({"output", "role", "spk"}).ok());
  REQUIRE_FALSE(cmd({"output", "role", "spk", "left", "80", "90"}).ok());

  const auto preset = cmd({"output", "preset", "spk", "warm"});
  REQUIRE(preset->method == "output.set_eq_preset");
  REQUIRE(preset->params == Json{{"id", "spk"}, {"preset", "warm"}});
  const auto bypass = cmd({"output", "eq-bypass", "spk", "on"});
  REQUIRE(bypass->method == "output.bypass_eq");
  REQUIRE(bypass->params["bypass"] == true);
  REQUIRE_FALSE(cmd({"output", "eq-bypass", "spk", "maybe"}).ok());
  const auto copy = cmd({"output", "copy-eq", "a", "b"});
  REQUIRE(copy->method == "output.copy_eq");
  REQUIRE(copy->params == Json{{"from", "a"}, {"to", "b"}});
  REQUIRE_FALSE(cmd({"output", "copy-eq", "a"}).ok());
  REQUIRE(cmd({"output", "response", "spk"})->params == Json{{"id", "spk"}});
  REQUIRE(cmd({"output", "response", "spk", "31"})->params["points"] == 31);
  REQUIRE_FALSE(cmd({"output", "response", "spk", "many"}).ok());

  const auto bands = cmd({"group", "eq", R"([{"type":"peaking","frequency_hz":1000,"q":1,"gain_db":-3}])"});
  REQUIRE(bands->method == "group.set_eq");
  REQUIRE(bands->params["bands"][0]["gain_db"] == -3);
  REQUIRE(cmd({"group", "eq", "preset", "loudness"})->params == Json{{"preset", "loudness"}});
  REQUIRE(cmd({"group", "eq", "bypass", "off"})->params == Json{{"bypass", false}});
  REQUIRE_FALSE(cmd({"group", "eq"}).ok());
  REQUIRE_FALSE(cmd({"group", "eq", "{not json"}).ok());
  REQUIRE_FALSE(cmd({"group", "eq", "bypass", "2"}).ok());

  const auto layout = cmd({"group", "layout", "pair_sub", "110", "--sub", "spk2"});
  REQUIRE(layout->method == "group.set_layout");
  REQUIRE(layout->params == Json{{"layout", "pair_sub"}, {"crossover_hz", 110.0}, {"sub", "spk2"}});
  REQUIRE(cmd({"group", "layout", "party"})->params == Json{{"layout", "party"}});
  REQUIRE_FALSE(cmd({"group", "layout"}).ok());
  REQUIRE_FALSE(cmd({"group", "layout", "pair_sub", "--sub"}).ok());
  REQUIRE(cmd({"presets"})->method == "eq.presets");
  REQUIRE_FALSE(cmd({"presets", "all"}).ok());
  // The older commands are still themselves.
  REQUIRE(cmd({"output", "eq", "spk", "[]"})->method == "output.set_eq");
  REQUIRE(cmd({"group", "list"})->method == "group.list");
}

TEST_CASE("presets and a response curve are printed as tables", "[apps][frequency]") {
  using api::Json;
  const auto presets = ctl::render(
      "eq.presets",
      Json{{"presets", {{{"name", "warm"}, {"about", "more bass, less treble"}, {"bands", Json::array()}}}}});
  REQUIRE(presets == "warm            more bass, less treble\n");
  const auto curve = ctl::render("output.response", Json{{"hz", {20.0, 1000.0}}, {"db", {-24.04, 3.0}}});
  REQUIRE(curve == "HZ        DB\n20        -24.0\n1000      +3.0\n");
  REQUIRE(ctl::render("output.response", Json{{"hz", {20.0, "x"}}, {"db", {1.0}}}) ==
          "HZ        DB\n20        +1.0\n");
}

TEST_CASE("cli_calibrate_family_words_are_commands_not_outputs", "[apps]") {
  // Seen on real hardware (2026-11-24): "calibrate report" and "calibrate job 20" started calibration runs
  // over outputs named "report", "job" and "20", because the help lists them as one family.
  auto cmd = [](std::vector<std::string_view> v) {
    return ctl::parse_command(std::span<const std::string_view>(v));
  };
  REQUIRE(cmd({"calibrate", "report"})->method == "calibration.report");
  REQUIRE(cmd({"report"})->method == "calibration.report");
  const auto job = cmd({"calibrate", "job", "20"});
  REQUIRE(job->method == "job.status");
  REQUIRE(job->params["job"] == 20);
  const auto verify = cmd({"calibrate", "verify", "fake-0", "--wait"});
  REQUIRE(verify->method == "calibration.verify");
  REQUIRE(verify->params["id"] == "fake-0");
  REQUIRE(verify->wait_for_job);
  REQUIRE(cmd({"calibrate", "cancel", "3"})->method == "calibration.cancel");
  const auto run = cmd({"calibrate", "fake-0", "fake-1", "--wait"});
  REQUIRE(run->method == "calibration.start");
  REQUIRE(run->params["devices"].size() == 2);
  REQUIRE_FALSE(cmd({"calibrate", "fake-0", "--frob"}).ok());
}

TEST_CASE("cli_a_short_output_command_says_what_is_missing_and_ids_fit", "[apps]") {
  auto cmd = [](std::vector<std::string_view> v) {
    return ctl::parse_command(std::span<const std::string_view>(v));
  };
  const auto short_trim = cmd({"output", "trim", "0"});
  REQUIRE_FALSE(short_trim.ok());
  REQUIRE(short_trim.error().message.find("ID VALUE") != std::string::npos);
  REQUIRE(cmd({"output", "trim", "alsa:hw:0,0", "1.5"})->method == "output.set_trim");
  // A Bluetooth output's whole ID fits the calibration table (it was cut to "bluealsa:F8:BA:98:15~").
  const api::Json report{
      {"ok", true},
      {"kind", "calibration"},
      {"devices", api::Json::array({{{"id", "bluealsa:F8:BA:98:15:B9:C5"}, {"ok", true}}})}};
  REQUIRE(ctl::render("calibration.report", report).find("bluealsa:F8:BA:98:15:B9:C5") != std::string::npos);
}

#if !defined(_WIN32)  // BlueALSA and pthread names are Linux's
TEST_CASE("xrun_03_bluealsa_pcm_io_thread_is_raised_once", "[apps]") {
  // BlueALSA's plugin starts "pcm-io" inside the daemon to carry the Bluetooth audio; it did not inherit
  // real-time priority and ran late under load (an underrun each time). The promoter finds it and raises it
  // once (here with a stand-in for rtkit: no system service is called).
  std::binary_semaphore named{0};
  std::binary_semaphore done{0};
  std::atomic<std::uint64_t> helper_tid{0};
  std::jthread helper([&] {
    pthread_setname_np(pthread_self(), "pcm-io");
    helper_tid = static_cast<std::uint64_t>(gettid());
    named.release();
    done.acquire();
  });
  named.acquire();
  huysync::util::FakeClock clock;
  std::atomic<int> raised{0};
  std::atomic<std::uint64_t> raised_tid{0};
  std::atomic<std::uint32_t> raised_prio{0};
  {
    huysync::daemon::HelperThreadPromoter promoter(
        clock, nullptr, [&](std::uint64_t tid, std::uint32_t prio) {
          ++raised;
          raised_tid = tid;
          raised_prio = prio;  // checked below: Catch2's REQUIRE is for the test's own thread
          return std::string("granted priority 18");
        });
    promoter.scan();
    promoter.scan();  // seen: not again
  }
  done.release();
  REQUIRE(raised == 1);
  REQUIRE(raised_tid == helper_tid);
  REQUIRE(raised_prio == 18);  // the output threads' own priority
}
#endif
