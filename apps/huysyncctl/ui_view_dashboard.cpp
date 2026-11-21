// 'huysyncctl ui', Dashboard: what the group is doing.
#include <algorithm>
#include <cmath>

#include "ui_view_parts.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

Element group_panel(const UiModel& m, const Palette& p) {
  const api::Json& e = m.engine();
  const api::Json sync = json_object(m.group(), "sync");
  const bool active = e.contains("source_active") && e["source_active"].is_boolean() && e["source_active"];
  const std::string verdict = json_text(sync, "verdict", "idle");
  const Color vc = verdict == "in_sync"       ? p.good
                   : verdict == "acceptable"  ? p.warn
                   : verdict == "out_of_sync" ? p.bad
                                              : p.dim;
  const char* words = verdict == "in_sync"       ? "in sync"
                      : verdict == "acceptable"  ? "close"
                      : verdict == "out_of_sync" ? "out of sync"
                                                 : "idle";
  Elements first{label(" source  ", p),
                 text(clip(clean(json_text(e, "source", "-")), 24)),
                 text("  ● ") | color(active ? p.good : p.dim),
                 label(active ? "playing" : "silent", p),
                 label("   mode ", p),
                 text(json_text(e, "latency_mode", "-")),
                 label("   latency ", p),
                 text(fixed(json_number(e, "group_latency_ms"), 0) + " ms")};
  Elements second{label(" sync    ", p), text("● ") | color(vc), text(words)};
  if (verdict != "idle") {
    second.push_back(text("  " + fixed(json_number(sync, "skew_ms"), 2) + " ms apart"));
  }
  second.push_back(label("   buffer ", p));
  second.push_back(text(fixed(json_number(e, "ring_fill_ms"), 0) + " ms"));
  second.push_back(label("   source clock ", p));
  second.push_back(text(signed_fixed(json_number(e, "ingest_trim_ppm"), 1) + " ppm"));
  const SoundModel& s = m.sound();
  const auto on_off = [&](bool on) { return on ? text("on") | color(p.good) : label("off", p); };
  Elements third{label(" sound   ", p),
                 label("scene ", p),
                 text(s.scene().empty() ? "-" : clip(clean(s.scene()), 16)) |
                     color(s.crossfading() ? p.warn : Color(Color::Default)),
                 label("   night ", p),
                 on_off(s.night()),
                 label("   loudness ", p),
                 on_off(s.loudness())};
  if (s.loudness()) third.push_back(label(" " + signed_fixed(s.loudness_gain_db(), 1) + " dB", p));
  // Shown only while on: the line is full enough on an 80-column terminal.
  if (s.dialogue()) third.push_back(text("   dialogue") | color(p.good));
  if (s.mono()) third.push_back(text("   mono") | color(p.good));
  if (m.engine().contains("lipsync_ms"))
    third.push_back(label("   lip-sync " + fixed(json_number(m.engine(), "lipsync_ms"), 0) + " ms", p));
  third.push_back(label("   sleep ", p));
  third.push_back(s.sleep_remaining_s() > 0.0
                      ? text(fixed(std::ceil(s.sleep_remaining_s() / 60.0), 0) + " min") | color(p.accent)
                      : label("off", p));
  return panel("Group · " + clean(json_text(m.group(), "kind", "speakers")),
               vbox({hbox(std::move(first)), hbox(std::move(second)), hbox(std::move(third))}), p);
}

Element header_row(const Palette& p) {
  // 78 cells: what is left of 80 columns inside the frame.
  return hbox({text("  "), cell(label("OUTPUT", p), 17), cell(label("STATE", p), 11),
               right("ERR ms", 8) | color(p.dim), text(" "), cell(label("LAST SECS", p), 11),
               right("LAG", 6) | color(p.dim), right("PPM", 7) | color(p.dim),
               right("XRUN", 5) | color(p.dim), label("  LEVEL", p)});
}

Element output_row(const UiOutput& o, bool selected, const Palette& p) {
  const double peak = std::max(o.peak_db[0], o.peak_db[1]);
  const double hold = std::max(o.peak_hold_db[0], o.peak_hold_db[1]);
  Element name = text(shown_name(o.name, o.id, 16));
  if (selected) name = std::move(name) | bold;
  Element level = o.muted ? text("muted") | color(p.warn) : meter_bar(peak, hold, 8, p);
  return hbox({marker(selected, p), cell(std::move(name), 17), state_dot(o.state, p),
               cell(label(o.state.empty() ? "?" : clean(o.state), p), 9),
               right(signed_fixed(o.error_ms, 2), 8), text(" "),
               cell(text(sparkline(o.history, 10, 5.0)) | color(p.good), 11), right(fixed(o.lag_ms, 0), 6),
               right(signed_fixed(o.trim_ppm, 1), 7),
               right(std::to_string(o.xruns), 5) | color(o.xruns > 0 ? p.warn : Color(Color::Default)),
               text("  "), std::move(level)});
}

}  // namespace

Element dashboard_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  Elements rows{header_row(p)};
  for (std::size_t i = 0; i < m.outputs().size(); ++i) {
    rows.push_back(output_row(m.outputs()[i], i == m.selected(), p) | reflect(hits.outputs[i]));
  }
  Elements out{group_panel(m, p), panel("Outputs", vbox(std::move(rows)), p)};
  if (m.selected() < m.outputs().size()) {
    const UiOutput& o = m.outputs()[m.selected()];
    out.push_back(panel("Spectrum · " + shown_name(o.name, o.id, 40),
                        hbox({text(" "), spectrum(o.spectrum_db, m.spectrum_hz(), 6, 2, p), filler()}), p));
  }
  return vbox(std::move(out));
}

}  // namespace huysync::ctl::view
