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

Element room_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  const RoomModel& r = m.room();
  Elements outs;
  for (std::size_t i = 0; i < m.outputs().size(); ++i) {
    const auto& o = m.outputs()[i];
    outs.push_back(hbox({marker(i == m.selected(), p), text(shown_name(o.name, o.id, 30)),
                         label("  lag " + fixed(o.lag_ms, 0) + " ms (" + clean(o.lag_source) + ")", p)}) |
                   reflect(hits.outputs[i]));
  }
  if (outs.empty()) outs.push_back(label("  no outputs in the group", p));
  Element running = r.running_job() != 0 ? text(" ● measuring (x stops)") | color(p.accent)
                                         : label(" nothing being measured", p);
  return vbox({text(""), panel("Outputs (v verifies the selected one)", vbox(std::move(outs)), p), running,
               text_panel("Calibration: each output's delay", r.block("calibration.report"), "  reading…", p),
               text_panel("Room correction" + std::string(r.has_proposal() ? " (a applies, u undoes)" : ""),
                          r.block("room.proposal"), "  reading…", p)});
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
