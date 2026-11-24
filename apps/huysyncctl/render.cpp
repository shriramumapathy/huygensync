#include "render.hpp"

#include <cmath>
#include <cstdio>
#include <sstream>

namespace huysync::ctl {
namespace {

using api::Json;

std::string num(const Json& j, const char* key, int decimals = 1) {
  if (!j.contains(key) || !j[key].is_number()) return "-";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.*f", decimals, j[key].get<double>());
  return buf;
}
std::string str(const Json& j, const char* key) {
  return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : "-";
}

// Always leaves at least one space: a value as wide as its column would run into the next one.
std::string pad(std::string s, std::size_t w) {
  if (s.size() >= w) s = s.substr(0, w - 2) + "~";
  return s + std::string(w - s.size(), ' ');
}

// "good", "fair 1 dropout", "poor, away" ...; and the battery when the output reports one.
std::string health(const Json& m) {
  const Json h = m.value("health", Json::object());
  std::string s = str(h, "rating");
  if (const auto b = m.find("battery"); b != m.end() && b->is_number()) s += "  " + b->dump() + "%";
  if (const auto left = m.find("battery_minutes_left"); left != m.end() && left->is_number())
    s += " (" + std::to_string(left->get<int>()) + " min)";
  return s;
}

// "sbc (aac ldac)": the codec now, then the others it can switch to with 'huysyncctl codec'.
std::string codec(const Json& d) {
  const auto c = d.find("codec");
  if (c == d.end() || !c->is_string()) return "";
  std::string s = c->get<std::string>();
  std::string others;
  for (const auto& x : d.value("codecs", Json::array())) {
    if (x.is_string() && x.get<std::string>() != s)
      others += (others.empty() ? "" : " ") + x.get<std::string>();
  }
  std::string out = others.empty() ? s : s + " (" + others + ")";
  std::erase_if(out, [](char ch) { return ch < 0x20 || ch == 0x7f; });  // shown on a terminal: no escapes
  return out;
}

std::string battery(const Json& d) {
  const auto b = d.find("battery");
  return b != d.end() && b->is_number() ? b->dump() + "%" : "";
}

std::string member_table(const Json& members) {
  std::ostringstream o;
  o << pad("ID", 28) << pad("STATE", 10) << pad("ERROR ms", 10) << pad("TRIM ppm", 10) << pad("QUEUED ms", 11)
    << pad("LATENCY ms", 12) << pad("SOURCE", 14) << pad("XRUNS", 7) << "HEALTH\n";
  for (const auto& m : members) {
    o << pad(str(m, "id"), 28) << pad(str(m, "state"), 10) << pad(num(m, "sync_error_ms", 2), 10)
      << pad(num(m, "trim_ppm", 0), 10) << pad(num(m, "queued_ms"), 11) << pad(num(m, "latency_ms"), 12)
      << pad(str(m, "latency_source"), 14) << pad(m.contains("xruns") ? m["xruns"].dump() : "-", 7)
      << health(m) << "\n";
  }
  return o.str();
}

// One line a person can watch while testing: how far apart the outputs are, and what that figure rests on.
std::string sync_line(const Json& group) {
  if (!group.is_object() || !group.contains("sync")) return "";
  const Json& s = group["sync"];
  const std::string verdict = str(s, "verdict");
  const std::string basis = str(s, "basis");
  std::ostringstream o;
  o << "sync:           ";
  if (verdict == "idle") {
    o << "no outputs in the group";
  } else {
    o << num(s, "skew_ms", 2) << " ms apart, "
      << (verdict == "in_sync"       ? "IN SYNC"
          : verdict == "acceptable"  ? "ACCEPTABLE"
          : verdict == "out_of_sync" ? "OUT OF SYNC"
                                     : "settling")
      << " (target " << num(s, "target_ms", 0) << " ms; "
      << (s.contains("playing") ? s["playing"].dump() : "0") << " of "
      << (s.contains("members") ? s["members"].dump() : "0") << " playing)\n"
      << "                latencies "
      << (basis == "measured"   ? "measured: this is what you should hear"
          : basis == "reported" ? "as the devices report them, not measured"
                                : "assumed for at least one output: what you hear may be further apart");
  }
  o << "\ngroup kind:     " << str(group, "kind");
  if (str(group, "kind") == "speakers")
    o << (group.value("auto_calibrate", false) ? ", measured automatically when an output joins"
                                               : ", automatic measurement off");
  if (group.contains("auto_join")) {
    o << "\nauto-join:      "
      << (group.value("auto_join", false) ? "on: outputs the group had join again when they appear"
                                          : "off: outputs that appear are only announced");
  }
  if (group.contains("self_heal") && group["self_heal"].is_object()) {
    const auto& h = group["self_heal"];
    o << "\nself-heal:      "
      << (h.value("enabled", false) ? "on: timing checked quietly while music plays" : "off");
    if (h.contains("listening") && h["listening"].is_string())
      o << " (the microphone is listening to " << h["listening"].get<std::string>() << ")";
    if (h.contains("last") && h["last"].is_object())
      o << "\n  last check:   " << h["last"].value("id", "") << ", " << h["last"].value("reason", "");
  }
  if (group.contains("codec_policy")) {
    o << "\ncodecs:         "
      << (str(group, "codec_policy") == "auto" ? "auto: chosen so the group fits the radio"
                                               : "fixed: as you set them");
  }
  return o.str();
}

std::string calibration_note(const Json& r) {
  if (!r.contains("calibration") || !r["calibration"].is_object()) return "";
  const Json& c = r["calibration"];
  if (c.contains("job")) {
    return "calibration: started as job " + c["job"].dump() +
           " (test sweeps will play; see 'huysyncctl report' when it is done)\n";
  }
  return "calibration: not started (" + str(c, "skipped") + ")\n";
}

}  // namespace

std::string render(const std::string& method, const Json& r) {
  std::ostringstream o;
  if (method == "engine.status") {
    o << "running:        " << (r.value("running", false) ? "yes" : "no") << "\n"
      << "source:         " << (str(r, "source") == "" ? "(none)" : str(r, "source"))
      << (r.value("source_active", false) ? " (active)" : "") << "\n"
      << "outputs:        " << (r.contains("outputs") ? r["outputs"].dump() : "0") << "\n"
      << "latency mode:   " << str(r, "latency_mode") << ", group latency " << num(r, "group_latency_ms")
      << " ms\n"
      << "ingest:         fill " << num(r, "ring_fill_ms") << " ms, trim " << num(r, "ingest_trim_ppm", 0)
      << " ppm";
    if (r.contains("lipsync_ms"))
      o << "\nlip-sync:       video players are told " << num(r, "lipsync_ms", 0)
        << " ms (they hold the picture back by as much)";
    if (const auto line = sync_line(r.value("group", Json::object())); !line.empty()) o << "\n" << line;
    return o.str();
  }
  if (method == "system.web_url") return str(r, "url");
  if (method == "shortcuts.get" || method == "shortcuts.set" || method == "shortcuts.reset") {
    o << pad("ACTION", 16) << pad("WEB", 6) << pad("TERMINAL", 10) << "WHAT\n";
    for (const auto& a : r.value("actions", Json::array())) {
      const auto key = [&](const char* k, const char* def) {
        if (!a.contains(k)) return std::string("-");
        std::string s = str(a, k);
        std::erase_if(s, [](char ch) { return ch < 0x20 || ch == 0x7f; });
        return s + (str(a, k) != str(a, def) ? " *" : "");
      };
      o << pad(str(a, "id"), 16) << pad(key("web", "default_web"), 6) << pad(key("tui", "default_tui"), 10)
        << str(a, "label") << "\n";
    }
    o << "(* changed from the default)";
    return o.str();
  }
  if (method == "hearing.list") {
    o << pad("PROFILE", 24) << pad("POINTS", 8) << "BOOSTS\n";
    for (const auto& p : r.value("profiles", Json::array())) {
      std::string boosts;
      for (const auto& b : p.value("bands", Json::array())) {
        if (!b.value("enabled", true)) continue;
        boosts +=
            (boosts.empty() ? "" : ", ") + num(b, "frequency_hz", 0) + " Hz +" + num(b, "gain_db", 1) + " dB";
      }
      o << pad(str(p, "name"), 24) << pad(std::to_string(p.value("points", Json::array()).size()), 8)
        << (boosts.empty() ? "none" : boosts) << "\n";
    }
    return o.str();
  }
  if (method == "device.list") {
    o << pad("OUTPUT", 34) << pad("KIND", 11) << pad("BACKEND", 10) << pad("GROUP", 9) << pad("BATTERY", 9)
      << pad("CODEC", 22) << "NAME\n";
    for (const auto& d : r.value("outputs", Json::array())) {
      // "known": the group had it before, and it joins by itself unless automatic joining is off.
      const std::string group = d.value("in_group", false) ? "member"
                                : d.value("known", false)  ? "known"
                                                           : "";
      o << pad(str(d, "id"), 34) << pad(str(d, "kind"), 11) << pad(str(d, "backend"), 10) << pad(group, 9)
        << pad(battery(d), 9) << pad(codec(d), 22) << str(d, "name") << "\n";
    }
    const auto bt = r.value("bluetooth", Json::array());
    if (!bt.empty()) {
      o << "\n"
        << pad("BLUETOOTH", 19) << pad("PAIRED", 8) << pad("CONNECTED", 11) << pad("BATTERY", 9)
        << pad("SIGNAL", 9) << "NAME\n";
      for (const auto& d : bt) {
        const auto rssi = d.find("rssi");
        o << pad(str(d, "address"), 19) << pad(d.value("paired", false) ? "yes" : "no", 8)
          << pad(d.value("connected", false) ? "yes" : "no", 11) << pad(battery(d), 9)
          << pad(rssi != d.end() && rssi->is_number() ? rssi->dump() + " dBm" : "", 9) << str(d, "name")
          << (d.value("audio_sink", true) ? "" : "  (not a speaker)") << "\n";
      }
    }
    return o.str();
  }
  if (method == "api.schema") {
    // The Markdown form is the document itself; the JSON form is meant for tools, so keep it readable.
    if (r.contains("markdown") && r["markdown"].is_string()) return r["markdown"].get<std::string>();
    return r.dump(2);
  }
  if (method == "state.get") return r.dump(2);
  if (method == "eq.presets") {
    for (const auto& p : r.value("presets", Json::array())) {
      o << pad(str(p, "name"), 16) << str(p, "about") << "\n";
    }
    return o.str();
  }
  if (method == "output.response") {
    const auto hz = r.value("hz", Json::array());
    const auto db = r.value("db", Json::array());
    o << pad("HZ", 10) << "DB\n";
    for (std::size_t i = 0; i < hz.size() && i < db.size(); ++i) {
      if (!hz[i].is_number() || !db[i].is_number()) continue;
      char line[48];
      std::snprintf(line, sizeof(line), "%-10.0f%+.1f\n", hz[i].get<double>(), db[i].get<double>());
      o << line;
    }
    return o.str();
  }
  if (method == "ownership.get" || method == "ownership.set_jack_route") {
    if (!r.value("available", false)) return "this daemon does not take outputs from the desktop";
    o << "outputs:  " << (str(r, "state") == "owned" ? "held by HuygenSync" : "with the desktop") << "\n";
    if (r.contains("jack_route")) o << "jack:     " << str(r, "jack_route") << "\n";
    for (const auto& h : r.value("headphones", Json::array())) {
      const std::string split = str(h, "split");
      o << "  card " << str(h, "card") << "   "
        << (split == "ready"         ? "headphones are an output of their own"
            : split == "needs_setup" ? "headphones can be an output of their own: sudo "
                                       "./scripts/setup_independent_headphones.sh, then restart"
                                     : "headphones share the speakers' output")
        << "\n";
    }
    for (const auto& h : r.value("held", Json::array())) {
      if (h.is_string()) o << "  holds    " << h.get<std::string>() << "\n";
    }
    for (const auto& h : r.value("problems", Json::array())) {
      if (h.is_string()) o << "  problem  " << h.get<std::string>() << "\n";
    }
    return o.str();
  }
  if (method == "group.list") {
    o << member_table(r.value("members", Json::array()));
    if (const auto line = sync_line(r.value("group", Json::object())); !line.empty())
      o << "\n" << line << "\n";
    return o.str();
  }
  if (method == "group.configure") return sync_line(r);
  if (method == "scene.list") {
    o << pad("SCENE", 24) << "AT\n";
    for (const auto& s : r.value("scenes", Json::array())) {
      o << pad(str(s, "name"), 24) << (s.contains("at") ? str(s, "at") : "") << "\n";
    }
    if (const std::string cur = r.value("current", std::string()); !cur.empty())
      o << "\ncurrent: " << cur << (r.value("crossfading", false) ? " (crossfading)" : "") << "\n";
    return o.str();
  }
  if (method == "room.proposal") {
    o << pad("ID", 22) << pad("FLATNESS NOW", 14) << pad("AFTER", 9) << pad("GAIN dB", 9) << "BANDS\n";
    for (const auto& d : r.value("devices", Json::array())) {
      if (!d.value("ok", false)) {
        o << pad(str(d, "id"), 22) << "not measured: " << str(d, "reason") << "\n";
        continue;
      }
      o << pad(str(d, "id"), 22) << pad("±" + num(d, "deviation_before_db") + " dB", 14)
        << pad("±" + num(d, "deviation_after_db") + " dB", 9) << pad(num(d, "gain_db"), 9)
        << d.value("eq", Json::array()).size() << "\n";
    }
    o << "\n'huysyncctl room apply' sets these equalisers (in place of each output's own) and gains; "
         "'room undo' puts back what was there.";
    return o.str();
  }
  if (method == "mqtt.status") {
    if (!r.value("enabled", false))
      return "Home Assistant (MQTT) is off: set [mqtt] enabled = true and host in the configuration\n";
    o << "Home Assistant (MQTT): " << (r.value("connected", false) ? "connected to " : "not connected to ")
      << str(r, "broker");
    if (r.contains("error") && !str(r, "error").empty()) o << " (" << str(r, "error") << ")";
    o << "\n";
    return o.str();
  }
  if (method == "receivers.list") {
    if (!r.value("looked", false)) return "this daemon does not look for receivers\n";
    for (const auto& x : r.value("receivers", Json::array())) {
      o << pad(str(x, "name"), 18);
      if (!x.value("installed", false)) {
        o << "not installed (packaging/receivers/ says how)\n";
        continue;
      }
      o << str(x, "program") << ": " << (x.value("running", false) ? "running" : "not running");
      if (x.contains("routed") && !x.value("routed", true)) o << ", NOT playing into HuygenSync";
      if (x.value("playing", false)) o << ", playing " << str(x, "artist") << " - " << str(x, "title");
      o << "\n";
    }
    o << str(r, "note") << "\n";
    return o.str();
  }
  if (method == "lipsync.check") {
    if (!r.value("ok", false)) return "no result: " + str(r, "reason") + "\n";
    const double off = r.value("offset_ms", 0.0);
    char line[256];
    std::snprintf(line, sizeof(line),
                  "the sound is %.1f ms %s (%d flashes, spread %.1f ms, camera %.0f fps)\n"
                  "huysyncctl lipsync trim %.1f   takes it\n",
                  std::abs(off), off >= 0 ? "late" : "early", r.value("events", 0), r.value("spread_ms", 0.0),
                  r.value("fps", 0.0), r.value("trim_ms", 0.0));
    return line;
  }
  if (method == "zone.list") {
    // One line per zone, then its outputs one per line: an output id is never cut in the middle.
    o << pad("ZONE", 16) << pad("SOURCE", 26) << "OUTPUTS\n";
    for (const auto& z : r.value("zones", Json::array())) {
      const auto members = z.value("members", Json::array());
      o << pad(str(z, "name"), 16)
        << pad(str(z, "source") + (z.value("playing", false) ? "" : " (silent)"), 26) << members.size()
        << "\n";
      for (const auto& m : members) {
        if (m.is_string()) o << "    " << m.get<std::string>() << "\n";
      }
    }
    return o.str();
  }
  if (method == "remote.invite") {
    o << "Guest link for " << str(r, "name") << " (" << str(r, "scope") << ")";
    if (r.value("expires_at", 0) != 0) o << ", ends at unix time " << r.value("expires_at", 0);
    o << "\nIt is a key: give it only to them. On their phone, open:\n";
    for (const auto& u : r.value("links", Json::array())) {
      if (u.is_string()) o << "  " << u.get<std::string>() << "\n";
    }
    o << "Revoke it with: huysyncctl remote revoke " << str(r, "id");
    return o.str();
  }
  if (method == "remote.status" || method == "remote.pair") {
    if (!r.value("available", false))
      return "The phone remote is off: start huysyncd with --remote (or [api] remote = true).";
    const auto urls = r.value("urls", Json::array());
    if (method == "remote.pair") {
      o << "Pairing code: " << str(r, "code") << "   (works once, for " << num(r, "expires_in_s", 0)
        << " s)\n";
      if (urls.empty()) o << "This computer has no address on a private network yet.\n";
      for (const auto& u : urls) {
        if (u.is_string())
          o << "On the phone, open: " << u.get<std::string>() << "#pair=" << str(r, "code") << "\n";
      }
      return o.str();
    }
    o << "phone remote: " << (r.value("enabled", false) ? "listening" : "not listening")
      << (r.value("https", false) ? " (HTTPS)" : "") << "\n";
    if (r.value("https", false)) {
      for (const auto& u : r.value("setup_urls", Json::array())) {
        if (u.is_string()) o << "  first time on a phone, open: " << u.get<std::string>() << "\n";
      }
      o << "  the phone must show this fingerprint: " << str(r, "fingerprint") << "\n";
    }
    for (const auto& u : urls) {
      if (u.is_string()) o << "  " << u.get<std::string>() << "\n";
    }
    const auto devices = r.value("devices", Json::array());
    o << (devices.empty() ? "no paired devices" : "paired devices:") << "\n";
    for (const auto& d : devices) {
      const std::string scope =
          d.contains("scope") && d["scope"].is_string() ? d["scope"].get<std::string>() : "";
      o << "  " << pad(str(d, "id"), 10) << pad(str(d, "name"), 24)
        << (scope.empty()                    ? "phone"
            : scope.starts_with("listener:") ? "listener of " + scope.substr(9)
                                             : "guest speaker")
        << (d.value("expires_at", 0) != 0
                ? "  (ends at unix time " + std::to_string(d.value("expires_at", 0)) + ")"
                : "")
        << "\n";
    }
    return o.str();
  }
  if (method == "source.list") {
    std::string kinds;
    for (const auto& k : r.value("kinds", Json::array()))
      kinds += (kinds.empty() ? "" : ", ") + str(k, "kind");
    o << "current: " << (str(r, "current").empty() ? "-" : str(r, "current"))
      << (r.value("active", false) ? " (playing)" : " (silent)") << "\n"
      << "kinds: " << kinds << "\n";
    return o.str();
  }
  if (method == "system.doctor") {
    const auto findings = r.value("findings", Json::array());
    if (findings.empty()) return "Nothing wrong found: the outputs are held, playing and in sync.";
    for (const auto& f : findings) {
      const std::string sev = str(f, "severity");
      o << (sev == "error"     ? "✗ "
            : sev == "warning" ? "! "
                               : "· ")
        << pad(sev, 8) << str(f, "title") << "\n"
        << "            " << str(f, "fix") << "  [" << str(f, "code") << "]\n";
    }
    return o.str();
  }
  if (method == "group.sleep") {
    const double m = r.value("minutes", 0.0);
    if (m <= 0.0) return "sleep timer off";
    return "the volume fades out and the source stops in " + num(r, "minutes", 0) + " minutes";
  }
  if (method == "calibration.report" && r.contains("devices")) {
    o << (r.value("ok", false) ? "calibration succeeded" : "calibration failed") << " (" << str(r, "kind")
      << ")\n";
    o << pad("ID", 22) << pad("RESULT", 8) << pad("MEASURED ms", 13) << pad("ERROR ms", 10)
      << pad("SPREAD ms", 11) << "REASON\n";
    for (const auto& d : r["devices"]) {
      o << pad(str(d, "id"), 22) << pad(d.value("ok", false) ? "ok" : "failed", 8)
        << pad(num(d, "measured_ms", 2), 13) << pad(num(d, "error_ms", 2), 10)
        << pad(num(d, "spread_ms", 2), 11) << str(d, "reason") << "\n";
    }
    return o.str();
  }
  if (r.is_object() && r.contains("id") && r.contains("state"))
    return member_table(Json::array({r})) + calibration_note(r);
  return r.dump(2, ' ', false, Json::error_handler_t::replace);
}

Json daemon_absent(const std::string& socket, const std::string& why) {
  return Json{
      {"ok", false},
      {"findings",
       {Json{{"code", "daemon.not_running"},
             {"severity", "error"},
             {"title", "huysyncd is not running, or not on " + socket + " (" + why + ")"},
             {"fix", "Start it: 'systemctl --user start huysyncd', or run 'huysyncd' in a terminal."}}}}};
}

std::string render_dashboard(const Json& t) {
  std::ostringstream o;
  const auto& e = t.value("engine", Json::object());
  o << "HuygenSync   source: " << str(e, "source") << "   group latency " << num(e, "group_latency_ms")
    << " ms   ring " << num(e, "ring_fill_ms") << " ms   ingest " << num(e, "ingest_trim_ppm", 0)
    << " ppm\n\n";
  o << member_table(t.value("devices", Json::array()));
  if (const auto line = sync_line(t.value("group", Json::object())); !line.empty()) o << "\n" << line << "\n";
  return o.str();
}

}  // namespace huysync::ctl
