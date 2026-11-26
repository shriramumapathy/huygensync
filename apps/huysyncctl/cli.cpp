#include "cli.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <map>

#include "huysync/api/api_server.hpp"

#include "ui_theme.hpp"

namespace huysync::ctl {
namespace {

using api::Json;

Error usage_error(const std::string& m) { return Error{ErrorCode::kInvalidArgument, m}; }
constexpr const char* kRemoteUsage =
    "remote | remote pair | remote revoke ID | remote invite listener OUTPUT [HOURS] | remote invite speaker "
    "[HOURS]";

Result<double> number(std::string_view s) {
  double v = 0.0;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || p != s.data() + s.size()) return usage_error("not a number: " + std::string(s));
  return v;
}

// "key=value" words become params; numbers and true/false keep their type.
Result<Json> key_values(std::span<const std::string_view> words) {
  Json out = Json::object();
  for (auto w : words) {
    const auto eq = w.find('=');
    if (eq == std::string_view::npos || eq == 0)
      return usage_error("expected key=value, got '" + std::string(w) + "'");
    const std::string key(w.substr(0, eq));
    const auto val = w.substr(eq + 1);
    if (auto n = number(val); n) {
      out[key] = *n;
    } else if (val == "true" || val == "false") {
      out[key] = val == "true";
    } else {
      out[key] = std::string(val);
    }
  }
  return out;
}

}  // namespace

std::string usage() {
  return "usage: huysyncctl [--socket PATH] [--json] [--timeout S] [--zone NAME] COMMAND\n"
         "  (--zone: talk to that zone; without it, the main zone)\n"
         "  status                          engine status\n"
         "  devices                         outputs and Bluetooth devices\n"
         "  group list | add ID [LATENCY_MS] [--no-calibrate] | remove ID | volume GAIN\n"
         "        kind speakers|earphones | auto-calibrate on|off | auto-join on|off | codecs auto|fixed\n"
         "        heal on|off (check timing quietly while music plays; the microphone listens)\n"
         "        start-source loopback|capture|none (what the main zone plays when the daemon starts)\n"
         "        eq JSON | eq preset NAME | eq bypass on|off\n"
         "        layout stereo|party|pair|stereo_sub|pair_sub [HZ] [--sub ID]\n"
         "  presets                         the named equaliser curves\n"
         "  profile save NAME | load NAME | list\n"
         "  source list | select KIND [key=value ...] | stop\n"
         "         mix KIND[:GAIN] ... [--duck N] | mix-gain INDEX GAIN   several sources at once\n"
         "  scene list | save NAME | apply NAME [CROSSFADE_MS] | schedule NAME HH:MM|off\n"
         "  night on|off                    night mode: quiet parts up, loud parts down\n"
         "  compressor on|off | threshold=DB ratio=R knee=DB attack=MS release=MS makeup=DB\n"
         "  loudness on [TARGET_LUFS] | off  even out the loudness of what plays\n"
         "  watch open FILE | play | pause | seek SECONDS | stop | targets | show-on screen|TV_ID | delay "
         "MS\n"
         "                                  a video: its picture on a screen or TV, its sound on the "
         "speakers\n"
         "  voice dialogue on [AMOUNT] | off | voice mono on|off   clearer dialogue; mono\n"
         "  hearing tone ID HZ LEVEL_DB [left|right|both] [MS] | save NAME HZ:LEVEL_DB ... | list\n"
         "  output hearing ID NAME|off      play an output through a hearing profile\n"
         "  shortcuts | shortcuts set web|tui ACTION KEY | shortcuts reset [web|tui]   keyboard shortcuts\n"
         "  web                             the web UI's address, to open in a browser\n"
         "  sleep MINUTES | off             fade out and stop after this long\n"
         "  room [--wait] [--phone] | show | apply | undo   measure the room; flatten each speaker, even out "
         "levels\n"
         "  output gain ID G | mute ID on|off | solo ID on|off | route ID stereo|left|right|mono\n"
         "         matrix ID LL LR RL RR | balance ID -1..1 | polarity ID normal|inverted\n"
         "         trim ID MS | latency ID MS | eq ID JSON | preset ID NAME | eq-bypass ID on|off\n"
         "         copy-eq FROM TO | response ID [POINTS]\n"
         "         crossover ID [hp=HZ] [lp=HZ] [slope=24|48] | crossover ID off\n"
         "         role ID full|left|right|centre|sub [HZ] [--with-sub]\n"
         "  latency-mode low|balanced|safe | custom MS\n"
         "  quality fast|balanced|best\n"
         "  calibrate [ID ...] [--wait] [--phone] | verify ID [--wait] | report | job ID | cancel JOB\n"
         "                  --phone: with the microphone of the phone showing \"Measure from here\"\n"
         "  calibrate cancel JOB             stop a calibration (puts back what it changed)\n"
         "  lipsync trim MS | check JSON          correct the delay players are told; check a phone's film\n"
         "  receivers                            AirPlay and Spotify receivers that play into HuygenSync\n"
         "  mqtt                                 Home Assistant through an MQTT broker: on, connected, why "
         "not\n"
         "  codec ID sbc|aac|aptx|aptx_hd|ldac   switch a Bluetooth speaker's codec (devices lists its "
         "choices)\n"
         "  rename ID NAME                       the name every interface shows (\"\": its own again)\n"
         "  scan on|off | pair|trust|connect|disconnect|forget ADDRESS [--no-wait]\n"
         "  ownership                       what the daemon has taken from the desktop, and any problem\n"
         "  jack auto|speakers|headphones|both   a laptop's speakers and headphone jack share one stream:\n"
         "                                  auto lets plugged-in headphones take over from the speakers\n"
         "  takeover | release [--no-wait]  take the outputs from the desktop | give them back\n"
         "  config get | set section.key=value ...\n"
         "  state                           everything that can be set, as the frontends see it\n"
         "  api-schema [--markdown]         every API method with its parameters and limits\n"
         "  call METHOD [JSON]              raw request\n"
         "  top [--once]                    live dashboard (--once: one frame, then exit)\n"
         "  ui [--theme NAME]               full-screen interface, keys and mouse; themes as the web's:\n"
         "                                  sand glacier lilac sage rose graphite, each also -dark or\n"
         "                                  -light (or HUYSYNC_THEME)\n"
         "  tune                            set each output's lag by ear, with the arrow keys\n"
         "  doctor                          what is wrong, if anything, and what to do about it\n"
         "  zone list | create NAME | remove NAME   groups with their own outputs and source\n"
         "  remote | remote pair | remote revoke ID  the phone remote: where, pair a phone, revoke one\n"
         "  diagnose [--out FILE]           bundle status, devices, config and telemetry for a bug report\n"
         "  shutdown                        stop the daemon\n"
         "More: man huysync (the manual), or /manual in the web interface.\n";
}

Result<GlobalOptions> parse_globals(std::span<const std::string_view> args, std::size_t& first) {
  GlobalOptions g;
  std::size_t i = 0;
  for (; i < args.size(); ++i) {
    const auto a = args[i];
    if (a == "--json") {
      g.json = true;
    } else if (a == "--socket" || a == "--timeout" || a == "--zone") {
      if (i + 1 >= args.size()) return usage_error(std::string(a) + " needs a value");
      if (a == "--zone") {
        g.zone = args[++i];
        if (!api::valid_zone_name(g.zone))
          return usage_error("--zone: 1..32 lower-case letters, digits or '-'");
      } else if (a == "--socket") {
        g.socket = args[++i];
      } else {
        auto n = number(args[++i]);
        if (!n || *n <= 0 || *n > 3600) return usage_error("--timeout must be 0..3600 seconds");
        g.timeout_s = *n;
      }
    } else {
      break;
    }
  }
  first = i;
  return g;
}

bool valid_ui_theme(std::string_view name) {
  const auto names = palette_themes();
  return std::find(names.begin(), names.end(), name) != names.end();
}

Result<Command> parse_command(std::span<const std::string_view> w) {
  Command c;
  if (w.empty() || w[0] == "help" || w[0] == "--help" || w[0] == "-h") {
    c.kind = Command::Kind::kHelp;
    return c;
  }
  if (auto frequency = parse_frequency_command(w)) return *frequency;
  if (auto dynamics = parse_dynamics_command(w)) return *dynamics;
  if (auto hearing = parse_hearing_command(w)) return *hearing;
  // The help lists "calibrate ... | verify ID | report | job ID" as one family: "calibrate report" is the
  // report, not a run over an output named "report".
  if (w.size() >= 2 && w[0] == "calibrate" && (w[1] == "report" || w[1] == "verify" || w[1] == "job")) {
    return parse_command(w.subspan(1));
  }
  const auto cmd = w[0];
  const auto args = w.subspan(1);
  auto need = [&](std::size_t n) -> Status {
    if (args.size() != n)
      return usage_error("'" + std::string(cmd) + "' takes " + std::to_string(n) + " argument(s)");
    return ok_status();
  };
  auto simple = [&](const char* method) -> Result<Command> {
    if (auto s = need(0); !s) return s.error();
    c.method = method;
    return c;
  };
  if (cmd == "status") return simple("engine.status");
  if (cmd == "doctor") return simple("system.doctor");
  if (cmd == "remote" && args.empty()) return simple("remote.status");
  if (cmd == "remote" && args.size() == 1 && args[0] == "pair") return c.method = "remote.pair", c;
  if (cmd == "remote" && args.size() == 2 && args[0] == "revoke") {
    c.method = "remote.revoke";
    c.params["id"] = std::string(args[1]);
    return c;
  }
  if (cmd == "remote" && args.size() >= 2 && args[0] == "invite" &&
      (args[1] == "listener" || args[1] == "speaker")) {
    // remote invite listener OUTPUT [HOURS] | remote invite speaker [HOURS]
    c.method = "remote.invite";
    c.params["kind"] = std::string(args[1]);
    std::size_t next = 2;
    if (args[1] == "listener") {
      if (args.size() < 3) return usage_error(kRemoteUsage);
      c.params["output"] = std::string(args[2]);
      next = 3;
    }
    if (args.size() > next + 1) return usage_error(kRemoteUsage);
    if (args.size() == next + 1) {
      auto h = number(args[next]);
      if (!h) return h.error();
      c.params["hours"] = *h;
    }
    return c;
  }
  if (cmd == "remote") return usage_error(kRemoteUsage);
  if (cmd == "zone" && args.size() == 1 && args[0] == "list") return c.method = "zone.list", c;
  if (cmd == "zone" && args.size() == 2 && (args[0] == "create" || args[0] == "remove")) {
    c.method = args[0] == "create" ? "zone.create" : "zone.remove";
    c.params["name"] = std::string(args[1]);
    return c;
  }
  if (cmd == "zone") return usage_error("zone list | create NAME | remove NAME");
  if (cmd == "devices") return simple("device.list");
  if (cmd == "report") return simple("calibration.report");
  if (cmd == "shutdown") return simple("engine.shutdown");
  if (cmd == "ui") {
    c.kind = Command::Kind::kUi;
    if (args.empty()) return c;
    if (args.size() != 2 || args[0] != "--theme" || !valid_ui_theme(args[1]))
      return usage_error(
          "ui [--theme auto|sand|glacier|lilac|sage|rose|graphite, or one with -dark or -light]");
    c.theme = std::string(args[1]);
    return c;
  }
  if (cmd == "tune") {
    if (!args.empty()) return usage_error("tune takes no arguments");
    c.kind = Command::Kind::kTune;
    return c;
  }
  if (cmd == "top") {
    c.kind = Command::Kind::kTop;
    if (args.size() == 1 && args[0] == "--once") {
      c.out_file = "once";
    } else if (!args.empty()) {
      return usage_error("top [--once]");
    }
    return c;
  }
  if (cmd == "diagnose") {
    c.kind = Command::Kind::kDiagnose;
    if (args.size() == 2 && args[0] == "--out") {
      c.out_file = args[1];
    } else if (!args.empty()) {
      return usage_error("diagnose [--out FILE]");
    }
    return c;
  }
  if (cmd == "group" && !args.empty()) {
    const auto sub = args[0];
    if (sub == "list" && args.size() == 1) return c.method = "group.list", c;
    if (sub == "add" && args.size() >= 2 && args.size() <= 4) {
      c.method = "group.add";
      c.params["id"] = std::string(args[1]);
      for (const auto a : args.subspan(2)) {
        if (a == "--no-calibrate" && !c.params.contains("calibrate")) {
          c.params["calibrate"] = false;
        } else if (!c.params.contains("latency_ms")) {
          auto n = number(a);
          if (!n) return n.error();
          c.params["latency_ms"] = *n;
        } else {
          return usage_error("group add ID [LATENCY_MS] [--no-calibrate]");
        }
      }
      return c;
    }
    if (sub == "kind" && args.size() == 2)
      return c.method = "group.configure", c.params["kind"] = std::string(args[1]), c;
    if (sub == "auto-calibrate" && args.size() == 2 && (args[1] == "on" || args[1] == "off"))
      return c.method = "group.configure", c.params["auto_calibrate"] = args[1] == "on", c;
    if (sub == "auto-join" && args.size() == 2 && (args[1] == "on" || args[1] == "off"))
      return c.method = "group.configure", c.params["auto_join"] = args[1] == "on", c;
    if (sub == "heal" && args.size() == 2 && (args[1] == "on" || args[1] == "off"))
      return c.method = "group.configure", c.params["self_heal"] = args[1] == "on", c;
    if (sub == "codecs" && args.size() == 2 && (args[1] == "auto" || args[1] == "fixed"))
      return c.method = "group.configure", c.params["codec_policy"] = std::string(args[1]), c;
    if (sub == "start-source" && args.size() == 2 &&
        (args[1] == "loopback" || args[1] == "capture" || args[1] == "none"))
      return c.method = "group.configure", c.params["start_source"] = std::string(args[1]), c;
    if (sub == "remove" && args.size() == 2)
      return c.method = "group.remove", c.params["id"] = std::string(args[1]), c;
    if (sub == "volume" && args.size() == 2) {
      auto n = number(args[1]);
      if (!n) return n.error();
      c.method = "group.set_volume";
      c.params["gain"] = *n;
      return c;
    }
    return usage_error(
        "group list | add ID [LATENCY_MS] [--no-calibrate] | remove ID | volume GAIN | "
        "kind speakers|earphones | auto-calibrate on|off | auto-join on|off | codecs auto|fixed | heal "
        "on|off | start-source loopback|capture|none");
  }
  if (cmd == "profile" && !args.empty()) {
    if (args[0] == "list" && args.size() == 1) return c.method = "group.list_profiles", c;
    if ((args[0] == "save" || args[0] == "load") && args.size() == 2) {
      c.method = args[0] == "save" ? "group.save_profile" : "group.load_profile";
      c.params["name"] = std::string(args[1]);
      return c;
    }
    return usage_error("profile save NAME | load NAME | list");
  }
  if (cmd == "source" && !args.empty()) {
    if (args[0] == "list" && args.size() == 1) return c.method = "source.list", c;
    if (args[0] == "select" && args.size() >= 2) {
      auto kv = key_values(args.subspan(2));
      if (!kv) return kv.error();
      c.method = "source.select";
      c.params["kind"] = std::string(args[1]);
      if (!kv->empty()) c.params["params"] = *kv;
      return c;
    }
    return usage_error("source list | select KIND [key=value ...]");
  }
  if (cmd == "output" && args.size() == 6 && args[0] == "matrix") {
    c.method = "output.set_matrix";
    c.params["id"] = std::string(args[1]);
    for (std::size_t i = 0; i < 4; ++i) {
      auto n = number(args[2 + i]);
      if (!n) return usage_error("output matrix ID LL LR RL RR");
      c.params[std::array<const char*, 4>{"ll", "lr", "rl", "rr"}[i]] = *n;
    }
    return c;
  }
  if (cmd == "output" && args.size() == 3) {
    const auto sub = args[0];
    c.params["id"] = std::string(args[1]);
    const auto v = args[2];
    if (sub == "mute" || sub == "solo") {
      if (v != "on" && v != "off") return usage_error("output " + std::string(sub) + " ID on|off");
      c.method = sub == "mute" ? "output.mute" : "output.solo";
      c.params[sub == "mute" ? "muted" : "solo"] = v == "on";
      return c;
    }
    if (sub == "polarity") {
      if (v != "normal" && v != "inverted") return usage_error("output polarity ID normal|inverted");
      c.method = "output.set_polarity";
      c.params["inverted"] = v == "inverted";
      return c;
    }
    if (sub == "route") {
      c.method = "output.set_route";
      c.params["route"] = std::string(v);
      return c;
    }
    if (sub == "eq") {
      const auto j = Json::parse(v, nullptr, false);
      if (j.is_discarded() || !j.is_array()) return usage_error("output eq ID '[{\"type\":...}]'");
      c.method = "output.set_eq";
      c.params["bands"] = j;
      return c;
    }
    const std::map<std::string_view, std::pair<const char*, const char*>> numeric{
        {"gain", {"output.set_gain", "gain"}},
        {"balance", {"output.set_balance", "balance"}},
        {"trim", {"output.set_trim", "trim_ms"}},
        {"latency", {"output.set_latency", "latency_ms"}}};
    if (const auto it = numeric.find(sub); it != numeric.end()) {
      auto n = number(v);
      if (!n) return n.error();
      c.method = it->second.first;
      c.params[it->second.second] = *n;
      return c;
    }
    return usage_error("unknown output command");
  }
  if (cmd == "latency-mode" && !args.empty()) {
    c.method = "engine.set_latency_mode";
    c.params["mode"] = std::string(args[0]);
    if (args.size() == 2) {
      auto n = number(args[1]);
      if (!n) return n.error();
      c.params["ms"] = *n;
    }
    return c;
  }
  if (cmd == "quality") {
    if (auto s = need(1); !s) return s.error();
    c.method = "engine.set_resampler_quality";
    c.params["quality"] = std::string(args[0]);
    return c;
  }
  if (cmd == "calibrate" && args.size() == 2 && args[0] == "cancel") {
    auto n = number(args[1]);
    if (!n || *n < 1) return usage_error("calibrate cancel JOB");
    c.method = "calibration.cancel";
    c.params["job"] = static_cast<std::int64_t>(*n);
    return c;
  }
  if (cmd == "mqtt") {
    if (!args.empty()) return usage_error("mqtt");
    return c.method = "mqtt.status", c;
  }
  if (cmd == "receivers") {
    if (!args.empty()) return usage_error("receivers");
    return c.method = "receivers.list", c;
  }
  if (cmd == "lipsync") {
    // lipsync trim MS | lipsync check JSON (what the phone's lip-sync check sends, e.g. "$(cat film.json)")
    if (args.size() == 2 && args[0] == "trim") {
      auto n = number(args[1]);
      if (!n) return n.error();
      c.method = "lipsync.set_trim";
      c.params["trim_ms"] = *n;
      return c;
    }
    if (args.size() == 2 && args[0] == "check") {
      const Json film = Json::parse(args[1], nullptr, false);
      if (!film.is_object()) return usage_error("lipsync check JSON: the JSON is not an object");
      c.method = "lipsync.check";
      c.params = film;
      return c;
    }
    return usage_error("lipsync trim MS | lipsync check JSON");
  }
  if (cmd == "rename") {
    if (args.size() != 2) return usage_error("rename ID NAME   (\"\" gives it back its own name)");
    c.method = "device.rename";
    c.params["id"] = std::string(args[0]);
    c.params["name"] = std::string(args[1]);
    return c;
  }
  if (cmd == "codec") {
    if (args.size() != 2) return usage_error("codec ID sbc|aac|aptx|aptx_hd|ldac");
    c.method = "device.set_codec";
    c.params["id"] = std::string(args[0]);
    c.params["codec"] = std::string(args[1]);
    return c;
  }
  if (cmd == "calibrate" || cmd == "verify") {
    Json devices = Json::array();
    for (auto a : args) {
      if (a == "--wait") {
        c.wait_for_job = true;
      } else if (a == "--phone" && cmd == "calibrate") {
        c.params["mic"] = "phone";
      } else if (a.starts_with("--")) {
        return usage_error("calibrate [ID ...] [--wait] [--phone]: unknown option '" + std::string(a) + "'");
      } else {
        devices.push_back(std::string(a));
      }
    }
    if (cmd == "verify") {
      if (devices.size() != 1) return usage_error("verify ID [--wait]");
      c.method = "calibration.verify";
      c.params["id"] = devices[0];
    } else {
      c.method = "calibration.start";
      if (!devices.empty()) c.params["devices"] = devices;
    }
    return c;
  }
  if (cmd == "job" || cmd == "cancel") {
    if (auto s = need(1); !s) return s.error();
    auto n = number(args[0]);
    if (!n || *n < 1) return usage_error("job ids are positive integers");
    c.method = cmd == "job" ? "job.status" : "job.cancel";
    c.params["job"] = static_cast<std::int64_t>(*n);
    return c;
  }
  if (cmd == "scan") {
    if (auto s = need(1); !s) return s.error();
    if (args[0] != "on" && args[0] != "off") return usage_error("scan on|off");
    c.method = "device.scan";
    c.params["on"] = args[0] == "on";
    return c;
  }
  // These start a job in the daemon; the command waits for it and reports how it ended.
  const bool no_wait = !args.empty() && args.back() == "--no-wait";
  const auto job_args = no_wait ? args.first(args.size() - 1) : args;
  if (cmd == "pair" || cmd == "trust" || cmd == "connect" || cmd == "disconnect" || cmd == "forget") {
    if (job_args.size() != 1) return usage_error(std::string(cmd) + " ADDRESS [--no-wait]");
    // Spelled out, so every method this program can send is written in it whole (scripts/check_parity.py).
    c.method = cmd == "pair"      ? "device.pair"
               : cmd == "trust"   ? "device.trust"
               : cmd == "connect" ? "device.connect"
               : cmd == "forget"  ? "device.forget"
                                  : "device.disconnect";
    c.params["address"] = std::string(job_args[0]);
    c.wait_for_job = !no_wait;
    return c;
  }
  if (cmd == "ownership") return simple("ownership.get");
  if (cmd == "jack") {
    if (args.empty()) return simple("ownership.get");
    if (auto s = need(1); !s) return s.error();
    c.method = "ownership.set_jack_route";
    c.params["route"] = std::string(args[0]);
    return c;
  }
  if (cmd == "state") return simple("state.get");
  if (cmd == "api-schema") {
    if (args.size() == 1 && args[0] == "--markdown") {
      c.params["format"] = "markdown";
    } else if (!args.empty()) {
      return usage_error("api-schema [--markdown]");
    }
    c.method = "api.schema";
    return c;
  }
  if (cmd == "takeover" || cmd == "release") {
    if (!job_args.empty()) return usage_error(std::string(cmd) + " [--no-wait]");
    c.method = cmd == "takeover" ? "ownership.takeover" : "ownership.release";
    c.wait_for_job = !no_wait;
    return c;
  }
  if (cmd == "config" && !args.empty()) {
    if (args[0] == "get" && args.size() == 1) return c.method = "config.get", c;
    if (args[0] == "set" && args.size() >= 2) {
      Json values = Json::object();
      for (auto kv : args.subspan(1)) {
        const auto dot = kv.find('.');
        const auto eq = kv.find('=');
        if (dot == std::string_view::npos || eq == std::string_view::npos || dot > eq) {
          return usage_error("config set section.key=value");
        }
        const std::string section(kv.substr(0, dot));
        const std::string_view rest = kv.substr(dot + 1);
        auto one = key_values(std::span<const std::string_view>(&rest, 1));
        if (!one) return one.error();
        for (auto& [k, v] : one->items()) values[section][k] = v;
      }
      c.method = "config.set";
      c.params["values"] = values;
      return c;
    }
    return usage_error("config get | set section.key=value ...");
  }
  if (cmd == "call" && (args.size() == 1 || args.size() == 2)) {
    c.method = std::string(args[0]);
    if (args.size() == 2) {
      const auto j = Json::parse(args[1], nullptr, false);
      if (j.is_discarded() || !j.is_object()) return usage_error("call METHOD '{...}'");
      c.params = j;
    }
    return c;
  }
  // Every complete "output ..." form was matched above: say what is missing rather than "unknown command".
  if (cmd == "output") {
    return usage_error(
        "output " + (args.empty() ? std::string("SETTING") : std::string(args[0])) +
        " ID VALUE: an output's ID and a value are needed (e.g. 'output trim alsa:hw:0,0 1.5'; "
        "'huysyncctl devices' lists the IDs)");
  }
  return usage_error("unknown command '" + std::string(cmd) + "'");
}

}  // namespace huysync::ctl
