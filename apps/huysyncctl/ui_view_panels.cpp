// 'huysyncctl ui', Room and System: what the daemon says about calibration, room correction, health,
// ownership, sources and zones, as the CLI prints it, with the keys that act on it.
#include <algorithm>

#include "ui_view_parts.hpp"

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

Element system_screen(const UiModel& m, const Palette& p) {
  const SystemModel& s = m.system_panel();
  const Element settings =
      hbox({label(" latency mode ", p), text(s.latency_mode().empty() ? "?" : s.latency_mode()) | bold,
            label("  (l)    resampler ", p), text(s.quality().empty() ? "?" : s.quality()) | bold,
            label("  (e)    headphone jack ", p), text(s.jack_route().empty() ? "?" : s.jack_route()) | bold,
            label("  (j)", p)});
  return vbox({text(""), settings,
               text_panel("Health (d checks again)", s.block("system.doctor"), "  checking…", p),
               text_panel("Outputs and the desktop (t takes over, g gives back)", s.block("ownership.get"),
                          "  reading…", p),
               hbox({text_panel("Zones (w: next)", s.block("zone.list"), "  reading…", p) | flex,
                     text_panel("Sources (s stops)", s.block("source.list"), "  reading…", p) | flex}) |
                   size(HEIGHT, LESS_THAN, 12),
               text_panel("Engine", s.block("engine.status"), "  reading…", p)});
}

}  // namespace huysync::ctl::view
