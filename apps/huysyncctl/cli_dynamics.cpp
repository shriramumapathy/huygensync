// The commands for scenes, night mode, the compressor, loudness normalisation, the sleep timer and room
// correction.
#include <algorithm>
#include <charconv>

#include "cli.hpp"

namespace huysync::ctl {
namespace {

using api::Json;
using Words = std::span<const std::string_view>;

constexpr const char* kSceneUsage =
    "scene list | save NAME | apply NAME [CROSSFADE_MS] | schedule NAME HH:MM|off";
constexpr const char* kCompressorUsage =
    "compressor on|off | compressor threshold=DB ratio=R knee=DB attack=MS release=MS makeup=DB";

Error usage_error(const std::string& m) { return Error{ErrorCode::kInvalidArgument, m}; }

std::optional<double> number(std::string_view s) {
  double v = 0.0;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || p != s.data() + s.size()) return std::nullopt;
  return v;
}

constexpr const char* kMixUsage =
    "source mix KIND[:GAIN] KIND[:GAIN] ... [--duck N] | source mix-gain INDEX GAIN   (sources counted from "
    "0)";

// source mix tone:0.5 loopback --duck 1: several kinds, each with an optional gain; --duck names the voice.
Result<Command> mix(Command c, Words a) {
  Json sources = Json::array();
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (a[i] == "--duck") {
      if (i + 1 >= a.size()) return usage_error(kMixUsage);
      const auto v = number(a[i + 1]);
      if (!v || *v < 0) return usage_error(kMixUsage);
      c.params["params"]["duck"] = Json{{"voice", static_cast<int>(*v)}};
      ++i;
      continue;
    }
    const auto colon = a[i].find(':');
    Json s{{"kind", std::string(a[i].substr(0, colon))}};
    if (colon != std::string_view::npos) {
      const auto g = number(a[i].substr(colon + 1));
      if (!g) return usage_error(kMixUsage);
      s["gain"] = *g;
    }
    sources.push_back(std::move(s));
  }
  if (sources.empty()) return usage_error(kMixUsage);
  c.method = "source.select";
  c.params["kind"] = "mix";
  c.params["params"]["sources"] = std::move(sources);
  return c;
}

Result<Command> scene(Command c, Words a) {
  if (a.size() == 1 && a[0] == "list") return c.method = "scene.list", c;
  if (a.size() == 2 && a[0] == "save") {
    c.method = "scene.save";
    c.params["name"] = std::string(a[1]);
    return c;
  }
  if ((a.size() == 2 || a.size() == 3) && a[0] == "apply") {
    c.method = "scene.apply";
    c.params["name"] = std::string(a[1]);
    if (a.size() == 3) {
      const auto ms = number(a[2]);
      if (!ms) return usage_error(kSceneUsage);
      c.params["crossfade_ms"] = *ms;
    }
    return c;
  }
  if (a.size() == 3 && a[0] == "schedule") {
    c.method = "scene.schedule";
    c.params["name"] = std::string(a[1]);
    c.params["at"] = a[2] == "off" ? std::string() : std::string(a[2]);
    return c;
  }
  return usage_error(kSceneUsage);
}

Result<Command> compressor(Command c, Words a) {
  c.method = "group.set_compressor";
  if (a.size() == 1 && (a[0] == "on" || a[0] == "off")) {
    c.params["enabled"] = a[0] == "on";
    return c;
  }
  if (a.empty()) return usage_error(kCompressorUsage);
  const std::pair<std::string_view, const char*> keys[] = {
      {"threshold", "threshold_db"}, {"ratio", "ratio"},        {"knee", "knee_db"},
      {"attack", "attack_ms"},       {"release", "release_ms"}, {"makeup", "makeup_db"}};
  for (const auto w : a) {
    const auto eq = w.find('=');
    if (eq == std::string_view::npos) return usage_error(kCompressorUsage);
    const auto v = number(w.substr(eq + 1));
    const char* key = nullptr;
    for (const auto& [name, param] : keys) {
      if (w.substr(0, eq) == name) key = param;
    }
    if (!key || !v) return usage_error(kCompressorUsage);
    c.params[key] = *v;
  }
  return c;
}

}  // namespace

std::optional<Result<Command>> parse_dynamics_command(Words w) {
  if (w.empty()) return std::nullopt;
  Command c;
  const auto cmd = w[0];
  const Words a = w.subspan(1);
  if (cmd == "scene") return scene(c, a);
  if (cmd == "compressor") return compressor(c, a);
  if (cmd == "night") {
    if (a.size() != 1 || (a[0] != "on" && a[0] != "off")) return usage_error("night on|off");
    c.method = "group.night_mode";
    c.params["on"] = a[0] == "on";
    return c;
  }
  if (cmd == "loudness") {
    c.method = "source.set_loudness";
    if (a.size() == 1 && a[0] == "off") return c.params["enabled"] = false, c;
    if ((a.size() == 1 || a.size() == 2) && a[0] == "on") {
      c.params["enabled"] = true;
      if (a.size() == 2) {
        const auto t = number(a[1]);
        if (!t) return usage_error("loudness on [TARGET_LUFS] | off");
        c.params["target_lufs"] = *t;
      }
      return c;
    }
    return usage_error("loudness on [TARGET_LUFS] | off");
  }
  if (cmd == "sleep") {
    c.method = "group.sleep";
    if (a.size() == 1 && a[0] == "off") return c.params["minutes"] = 0, c;
    const auto m = a.size() == 1 ? number(a[0]) : std::nullopt;
    if (!m) return usage_error("sleep MINUTES | off");
    c.params["minutes"] = *m;
    return c;
  }
  if (cmd == "watch") {
    // Watch: a video's picture on a screen or TV, its sound on the group.
    constexpr const char* kWatchUsage =
        "watch open FILE | play | pause | seek SECONDS | stop | targets | show-on screen|TV_ID | delay MS";
    if (a.size() == 2 && a[0] == "open")
      return c.method = "watch.open", c.params["path"] = std::string(a[1]), c;
    if (a.size() == 1 && a[0] == "play") return c.method = "watch.play", c;
    if (a.size() == 1 && a[0] == "pause") return c.method = "watch.pause", c;
    if (a.size() == 1 && a[0] == "stop") return c.method = "watch.stop", c;
    if (a.size() == 1 && a[0] == "targets") return c.method = "watch.targets", c;
    if (a.size() == 2 && a[0] == "show-on")
      return c.method = "watch.show_on", c.params["target"] = std::string(a[1]), c;
    if (a.size() == 2 && (a[0] == "seek" || a[0] == "delay")) {
      const auto v = number(a[1]);
      if (!v || (a[0] == "seek" && *v < 0)) return usage_error(kWatchUsage);
      if (a[0] == "seek") return c.method = "watch.seek", c.params["s"] = *v, c;
      return c.method = "watch.picture_delay", c.params["ms"] = *v, c;
    }
    return usage_error(kWatchUsage);
  }
  if (cmd == "source" && a.size() == 1 && a[0] == "stop") return c.method = "source.stop", c;
  if (cmd == "source" && !a.empty() && a[0] == "mix") return mix(c, a.subspan(1));
  if (cmd == "source" && a.size() == 3 && a[0] == "mix-gain") {
    const auto i = number(a[1]);
    const auto g = number(a[2]);
    if (!i || !g || *i < 0 || *i != static_cast<int>(*i)) return usage_error(kMixUsage);
    c.method = "source.set_mix_gain";
    c.params["index"] = static_cast<int>(*i);
    c.params["gain"] = *g;
    return c;
  }
  if (cmd == "room") {
    if (std::all_of(a.begin(), a.end(), [](std::string_view x) { return x == "--wait" || x == "--phone"; })) {
      c.method = "room.measure";
      for (const auto x : a) {
        if (x == "--wait") c.wait_for_job = true;
        if (x == "--phone") c.params["mic"] = "phone";  // the paired phone that is listening, at the seat
      }
      return c;
    }
    if (a.size() == 1 && a[0] == "show") return c.method = "room.proposal", c;
    if (a.size() == 1 && a[0] == "apply") return c.method = "room.apply", c;
    if (a.size() == 1 && a[0] == "undo") return c.method = "room.undo", c;
    return usage_error("room [--wait] [--phone] | show | apply | undo");
  }
  return std::nullopt;
}

}  // namespace huysync::ctl
