// 'huysyncctl ui', Room and System: what the daemon says about calibration, room correction, health,
// ownership, sources and zones, as the CLI prints it, with the keys that act on it.
#include <algorithm>
#include <cctype>

#include "huysync/api/source_words.hpp"

#include "ui_view_parts.hpp"
#include "ui_words.hpp"

namespace huysync::ctl::view {

using namespace ftxui;

namespace {

// A line as the CLI prints it, in two roles: "label: value" and "LABEL   value" lines get a quiet label
// and a bright value; a line of headings is all label; anything else is value.
Element styled(const std::string& line, const Palette& p) {
  const std::string l = clean(line);
  const auto colon = l.find(": ");
  if (colon != std::string::npos && colon < 28) {
    return hbox({text(l.substr(0, colon + 1)) | color(p.dim), text(l.substr(colon + 1)) | color(p.value)});
  }
  const bool headings =
      !l.empty() && std::none_of(l.begin(), l.end(), [](char c) { return c >= 'a' && c <= 'z'; });
  return text(l) | color(headings ? p.dim : p.value);
}

}  // namespace

Element text_panel(const std::string& title, const std::vector<std::string>& lines, const char* empty,
                   const Palette& p) {
  Elements rows;
  for (const auto& l : lines) rows.push_back(styled(l, p));
  if (rows.empty()) rows.push_back(label(empty, p));
  return panel(title, vbox(std::move(rows)), p);
}

namespace {

// How clear a measurement was, from its peak over the noise floor.
std::string clarity_word(double peak_to_floor_db) {
  return peak_to_floor_db >= 30.0 ? "clear" : peak_to_floor_db >= 18.0 ? "fair" : "faint";
}

const api::Json* entry_for(const api::Json& devices, const std::string& id) {
  for (const auto& d : devices) {
    if (json_text(d, "id") == id) return &d;
  }
  return nullptr;
}

}  // namespace

Element room_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  const RoomModel& r = m.room();
  double longest = 1.0;
  for (const auto& o : m.outputs()) longest = std::max(longest, o.lag_ms);
  const api::Json report_devices = r.report().value("devices", api::Json::array());
  Elements timing;
  for (std::size_t i = 0; i < m.outputs().size(); ++i) {
    const auto& o = m.outputs()[i];
    const bool selected = i == m.selected();
    Elements row{marker(selected, p),
                 text(shown_name(o.name, o.id, 28)) | (selected ? bold : nothing) | color(p.value) |
                     size(WIDTH, EQUAL, 30),
                 slider(o.lag_ms / longest, 24, selected ? p.accent : p.dim, p),
                 right(fixed(o.lag_ms, 0) + " ms", 8) | color(p.value),
                 label("  " + delay_source_word(o.lag_source), p)};
    timing.push_back(hbox(std::move(row)) | reflect(hits.outputs[i]));
    if (const api::Json* d = entry_for(report_devices, o.id)) {
      const bool ok = d->value("ok", false);
      const std::string said = ok ? "last measured " + fixed(json_number(*d, "measured_ms"), 1) + " ms, ±" +
                                        fixed(json_number(*d, "spread_ms"), 1) + " ms, " +
                                        clarity_word(json_number(*d, "peak_to_floor_db"))
                                  : "last measurement failed: " + clean(json_text(*d, "reason"));
      timing.push_back(hbox({text("     "), text(said) | color(ok ? p.dim : p.warn)}));
    }
  }
  if (timing.empty()) timing.push_back(label("No speakers in this zone: add some on Speakers (2).", p));
  if (r.running_job() != 0) {
    timing.push_back(text(""));
    timing.push_back(hbox({text("● measuring…") | bold | color(p.accent), label("  x stops", p)}));
  }

  Elements room;
  if (!r.has_proposal()) {
    room.push_back(text("The room has not been measured.") | color(p.value));
    room.push_back(
        label("m plays a sweep on each speaker and listens; nothing changes until you apply it.", p));
  } else {
    for (const auto& d : r.proposal().value("devices", api::Json::array())) {
      const std::string id = json_text(d, "id");
      std::string name = id;
      for (const auto& o : m.outputs())
        if (o.id == id) name = o.name;
      if (!d.value("ok", false)) {
        room.push_back(hbox({text(shown_name(name, id, 28)) | color(p.value) | size(WIDTH, EQUAL, 30),
                             label("not measured: " + clean(json_text(d, "reason")), p)}));
        continue;
      }
      room.push_back(
          hbox({text(shown_name(name, id, 28)) | color(p.value) | size(WIDTH, EQUAL, 30),
                label("evenness ±" + fixed(json_number(d, "deviation_before_db"), 1) + " dB  →  ", p),
                text("±" + fixed(json_number(d, "deviation_after_db"), 1) + " dB") | bold | color(p.good),
                label("   level " + signed_fixed(json_number(d, "gain_db"), 1) + " dB", p)}));
    }
    room.push_back(text(""));
    room.push_back(hbox({text("a") | bold | color(p.accent), label(" applies it   ", p),
                         text("u") | bold | color(p.accent), label(" puts back what was there", p)}));
  }
  return vbox(
      {panel("Timing  · c measures every speaker, v checks the one chosen", vbox(std::move(timing)), p),
       panel("Room correction  · m measures the room", vbox(std::move(room)), p)});
}

namespace {

// A row of choices with the current one lit, and the key that steps through them.
Element choices(const std::string& key, const std::string& name, const std::vector<std::string>& all,
                const std::string& now, const Palette& p) {
  Elements row{text(key) | bold | color(p.accent) | size(WIDTH, EQUAL, 3),
               text(name) | color(p.value) | size(WIDTH, EQUAL, 16)};
  for (const auto& c : all) {
    const bool on = c == now;
    // The dot as well as the colour: with NO_COLOR, or to a screen reader, the choice still shows.
    row.push_back(on ? text(" ● " + c + " ") | bold | bgcolor(p.accent) | color(p.base)
                     : text("   " + c + " ") | color(p.dim));
    row.push_back(text(" "));
  }
  return hbox(std::move(row));
}

// What the daemon holds, in a sentence per kind: sound cards counted, speakers counted (never their
// addresses), the rest as the daemon says it.
std::vector<std::string> held_words(const api::Json& held) {
  int cards = 0;
  int speakers = 0;
  bool mixers = false;
  std::vector<std::string> other;
  for (const auto& h : held) {
    if (!h.is_string()) continue;
    const std::string t = h.get<std::string>();
    if (t.starts_with("sound card ")) {
      ++cards;
    } else if (t.starts_with("speaker ")) {
      ++speakers;
    } else if (t.starts_with("mixer of ")) {
      mixers = true;
    } else {
      other.push_back(t);
    }
  }
  std::vector<std::string> out;
  if (cards > 0)
    out.push_back(std::to_string(cards) + (cards == 1 ? " sound card" : " sound cards") +
                  (mixers ? ", with their volume controls" : ""));
  if (speakers > 0)
    out.push_back(std::to_string(speakers) + (speakers == 1 ? " Bluetooth speaker" : " Bluetooth speakers"));
  for (auto& o : other) {
    if (!o.empty()) o[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(o[0])));
    out.push_back(std::move(o));
  }
  return out;
}

Element health_card(const SystemModel& s, const Palette& p) {
  Elements rows;
  const api::Json& d = s.doctor();
  if (!d.contains("findings")) {
    rows.push_back(label("Checking…", p));
  } else if (d["findings"].empty()) {
    rows.push_back(hbox({text("✓ ") | color(p.good), text("Nothing needs doing.") | color(p.value)}));
  }
  for (const auto& f : d.value("findings", api::Json::array())) {
    const std::string sev = json_text(f, "severity");
    const Color c = sev == "error" ? p.bad : sev == "warning" ? p.warn : p.dim;
    rows.push_back(hbox({text(sev == "error"     ? "✗ "
                              : sev == "warning" ? "! "
                                                 : "· ") |
                             bold | color(c),
                         text(clean(json_text(f, "title"))) | color(p.value)}));
    if (const std::string fix = json_text(f, "fix"); !fix.empty())
      rows.push_back(hbox({text("  "), paragraph(clean(fix)) | color(p.dim)}));
  }
  return panel("Health  · d checks again", vbox(std::move(rows)), p);
}

Element desktop_card(const SystemModel& s, const Palette& p) {
  const api::Json& o = s.ownership();
  Elements rows;
  const std::string state = json_text(o, "state");
  if (state == "owned") {
    rows.push_back(
        hbox({text("● ") | color(p.good), text("HuygenSync holds the outputs") | bold | color(p.value),
              label("  · g gives them back to the desktop", p)}));
    for (const auto& w : held_words(o.value("held", api::Json::array())))
      rows.push_back(hbox({text("   "), label(w, p)}));
  } else if (state.empty()) {
    rows.push_back(label("Reading…", p));
  } else {
    rows.push_back(hbox({text("○ ") | color(p.dim), text("The desktop has the outputs") | color(p.value),
                         label("  · t takes them for HuygenSync", p)}));
  }
  for (const auto& pr : o.value("problems", api::Json::array())) {
    if (pr.is_string()) rows.push_back(text("! " + clean(pr.get<std::string>())) | color(p.warn));
  }
  return panel("Outputs and the desktop", vbox(std::move(rows)), p);
}

Element zones_card(const SystemModel& s, const Palette& p) {
  Elements rows;
  for (const auto& z : s.zone_list().value("zones", api::Json::array())) {
    const std::string name = json_text(z, "name");
    const bool here = name == s.zone();
    const std::size_t n = z.contains("members") && z["members"].is_array() ? z["members"].size() : 0;
    const std::string src = json_text(z, "source");
    rows.push_back(
        hbox({text(here ? "▌ " : "  ") | color(p.accent),
              text(name == "main" ? std::string("Main zone") : clean(name)) | (here ? bold : nothing) |
                  color(p.value) | size(WIDTH, EQUAL, 22),
              label(std::to_string(n) + (n == 1 ? " speaker" : " speakers"), p) | size(WIDTH, EQUAL, 13),
              label(src.empty() ? std::string("nothing playing") : clean(api::source_words(src)), p)}));
  }
  if (rows.empty()) rows.push_back(label("Reading…", p));
  return panel("Zones  · w goes to the next", vbox(std::move(rows)), p);
}

// What plays now, and every kind of source this daemon has (source.list), in the web's words.
Element sources_card(const SystemModel& s, const Palette& p) {
  const api::Json& l = s.sources();
  const std::string now = json_text(l, "current");
  Elements kinds;
  for (const auto& k : l.value("kinds", api::Json::array())) {
    kinds.push_back(text(source_kind_word(json_text(k, "kind"))) | color(p.dim));
    kinds.push_back(text("   "));
  }
  if (kinds.empty()) kinds.push_back(label("Reading…", p));
  return panel(
      "What can play  · s stops what plays",
      vbox({hbox({text(now.empty() ? std::string("Nothing playing") : clean(api::source_words(now))) | bold |
                  color(p.value)}),
            hflow(std::move(kinds))}),
      p);
}

}  // namespace

Element system_screen(const UiModel& m, const Palette& p) {
  const SystemModel& s = m.system_panel();
  const api::Json& e = s.engine_status();
  Element playback = panel(
      "Playback",
      vbox({choices("l", "latency", {"low", "balanced", "safe"}, s.latency_mode(), p),
            choices("e", "resampler", {"fast", "balanced", "best"}, s.quality(), p),
            choices("j", "headphone jack", {"auto", "speakers", "headphones", "both"}, s.jack_route(), p),
            text(""),
            label(e.contains("group_latency_ms")
                      ? "Sound leaves " + fixed(json_number(e, "group_latency_ms"), 0) +
                            " ms after it arrives; video players are told to hold the picture " +
                            fixed(json_number(e, "lipsync_ms"), 0) + " ms."
                      : std::string(),
                  p)}),
      p);
  return vbox({playback, health_card(s, p), desktop_card(s, p), zones_card(s, p), sources_card(s, p)});
}

}  // namespace huysync::ctl::view
