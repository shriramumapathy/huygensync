// 'huysyncctl ui', Home: how in sync the zone is (the halo, the spread over the last minute) and what plays,
// beside every speaker in the zone: its kind, its state, its delay, where it stands and its volume.
#include <algorithm>
#include <cmath>

#include "huysync/api/source_words.hpp"

#include "ui_view_parts.hpp"
#include "ui_words.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

Color tone_for(double spread, const Palette& p) {
  return spread <= 1.0 ? p.good : spread <= 3.0 ? p.warn : p.bad;
}

Element sync_panel(const UiModel& m, const Palette& p) {
  std::vector<double> errors;
  for (const auto& o : m.outputs()) errors.push_back(o.error_ms);
  const double spread = spread_of(errors);
  const Color tone = tone_for(spread, p);
  const std::size_t n = errors.size();
  const char* sym = n == 0 ? "·" : spread <= 1.0 ? "✓" : spread <= 3.0 ? "⚠" : "✗";
  const char* title = n == 0          ? "No speakers"
                      : spread <= 1.0 ? "In sync"
                      : spread <= 3.0 ? "Close"
                                      : "Out of step";
  std::string why;
  if (n == 0) {
    why = "Add speakers on Speakers: press 2.";
  } else if (spread <= 1.0) {
    why = "Every speaker within 1 ms of the others.";
  } else {
    // The one furthest from the middle is the one to name.
    std::vector<double> sorted = errors;
    std::sort(sorted.begin(), sorted.end());
    const double middle = sorted[sorted.size() / 2];
    std::size_t worst = 0;
    for (std::size_t i = 1; i < n; ++i)
      if (std::abs(errors[i] - middle) > std::abs(errors[worst] - middle)) worst = i;
    const UiOutput& o = m.outputs()[worst];
    why = shown_name(o.name, o.id, 18) + " is " + fixed(std::abs(errors[worst] - middle), 1) + " ms off.";
  }
  Element halo = vbox(
      {braille_halo(errors, tone, 20, 6, p), hbox({filler(),
                                                   text(n < 2 ? "0.00" : fixed(spread, spread < 10 ? 2 : 1)) |
                                                       bold | color(spread > 1.5 ? tone : p.value),
                                                   label(" ms apart", p), filler()})});
  Element side = vbox({hbox({text(std::string(sym) + " " + title) | bold | color(n == 0 ? p.dim : tone)}),
                       paragraph(why) | color(p.value), text(""), label("the last minute", p),
                       braille_spread(m.spread_history(), 20, 2, 12.0, p),
                       hbox({label("60 s ago", p), filler(), label("now", p)})}) |
                 size(WIDTH, EQUAL, 21);
  return panel("Sync", hbox({std::move(halo) | size(WIDTH, EQUAL, 21), text(" "), std::move(side)}), p);
}

// What plays, in words, and the listening switches: lit when on, faint when off.
Element playing_panel(const UiModel& m, const Palette& p) {
  const api::Json& e = m.engine();
  const bool active = e.contains("source_active") && e["source_active"].is_boolean() && e["source_active"];
  const SoundModel& s = m.sound();
  const std::string src = json_text(e, "source");
  const auto chip = [&](const std::string& key, const std::string& name, bool on) {
    return hbox({text(" " + key) | bold | color(on ? p.accent : p.dim),
                 text(" " + name + " ") | (on ? bold : nothing) | color(on ? p.value : p.dim)});
  };
  Elements rows{
      hbox({text(src.empty() ? std::string("Nothing playing") : clean(api::source_words(src))) | bold |
                color(p.value),
            filler(),
            label(src.empty() ? ""
                  : active    ? "sounding"
                              : "silent",
                  p)}),
      label(s.scene().empty() ? std::string("no scene")
                              : clean(s.scene()) + " scene" + (s.crossfading() ? ", fading in" : ""),
            p),
      text(""),
      hbox({chip(m.shortcut("night", "n"), "night", s.night()),
            chip(m.shortcut("loudness", "u"),
                 s.loudness() ? "loudness " + signed_fixed(s.loudness_gain_db(), 1) + " dB" : "loudness",
                 s.loudness())}),
      hbox({chip(m.shortcut("dialogue", "D"), "dialogue", s.dialogue()),
            chip(m.shortcut("mono", "M"), "mono", s.mono()),
            chip(m.shortcut("sleep", "z"),
                 s.sleep_remaining_s() > 0.0
                     ? "sleep in " + fixed(std::ceil(s.sleep_remaining_s() / 60.0), 0) + " min"
                     : "sleep",
                 s.sleep_remaining_s() > 0.0)}),
  };
  if (e.contains("lipsync_ms"))
    rows.push_back(
        label("video players hold the picture " + fixed(json_number(e, "lipsync_ms"), 0) + " ms", p));
  return panel("Playing", vbox(std::move(rows)), p);
}

// One speaker: a dot in its state's colour, the name, its kind, the state in words, its delay, where it
// stands against the others (a lane, ±5 ms), and its volume. The selected one opens one more line.
Element speaker_row(const UiModel& m, const UiOutput& o, bool selected, const Palette& p, Color tone,
                    int width) {
  // The columns that give way first on a narrow terminal: where it stands, then its kind.
  const bool lane = width >= 86;
  const bool kind = width >= 66;
  const bool off = std::abs(o.error_ms) > 1.0;
  const bool in_step = o.state == "locked";
  const Color dot = o.state == "lost" ? p.bad : in_step ? (off ? tone : p.good) : p.warn;
  Element name = text(shown_name(o.name, o.id, 28)) | color(p.value);
  if (selected) name = std::move(name) | bold;
  Element volume = o.muted ? text("muted") | color(p.warn)
                           : hbox({slider(volume_fraction(o.gain), 8, selected ? p.accent : p.dim, p)});
  Elements cols{marker(selected, p), text("● ") | color(dot), std::move(name) | flex};
  if (kind) cols.push_back(cell(label(kind_word(o.id, o.name), p), 11));
  cols.push_back(cell(label(state_word(o.state), p), 12));
  cols.push_back(right(fixed(o.lag_ms, 0) + " ms", 7) | color(p.dim));
  if (lane) {
    cols.push_back(text("  "));
    cols.push_back(sync_lane(o.error_ms, 15, tone, p) | size(WIDTH, EQUAL, 16));
  }
  cols.push_back(text(" "));
  cols.push_back(cell(std::move(volume), 9));
  if (o.battery >= 0)
    cols.push_back(right(std::to_string(o.battery) + "%", 5) | color(o.battery < 25 ? p.warn : p.dim));
  Element row = hbox(std::move(cols));
  if (!selected) return row;
  Elements more{text("      "),
                label(signed_fixed(o.error_ms, 2) + " ms from the others  ·  clock " +
                          signed_fixed(o.trim_ppm, 1) + " ppm  ·  delay " + delay_source_word(o.lag_source),
                      p),
                filler()};
  if (m.confirming_remove()) more.push_back(text("press x again to remove it ") | bold | color(p.warn));
  return vbox({std::move(row), hbox(std::move(more))});
}

}  // namespace

Element now_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  std::vector<double> errors;
  for (const auto& o : m.outputs()) errors.push_back(o.error_ms);
  const Color tone = tone_for(spread_of(errors), p);
  Elements rows;
  for (std::size_t i = 0; i < m.outputs().size(); ++i)
    rows.push_back(speaker_row(m, m.outputs()[i], i == m.selected(), p, tone,
                               hits.width >= 130 ? hits.width - 52 : hits.width - 6) |
                   reflect(hits.outputs[i]));
  if (rows.empty()) rows.push_back(text(" No speakers here yet.") | color(p.value));
  rows.push_back(text(""));
  rows.push_back(hbox({text(" 2") | bold | color(p.accent), label("  add speakers on Speakers", p)}));
  const std::size_t n = m.outputs().size();
  Element speakers = panel(std::to_string(n) + (n == 1 ? " speaker" : " speakers"), vbox(std::move(rows)), p);
  // Wide: the sync and what plays down the left, the speakers beside them. Narrower: the two side by side
  // over the speakers. Narrow: one under the other. Nothing stretches to the bottom of the screen.
  if (hits.width >= 130) {
    Element side = vbox({sync_panel(m, p), playing_panel(m, p)}) | size(WIDTH, EQUAL, 46);
    return hbox({std::move(side), vbox({std::move(speakers), filler()}) | flex});
  }
  if (hits.width >= 96)
    return vbox(
        {hbox({sync_panel(m, p) | size(WIDTH, EQUAL, 46), playing_panel(m, p) | flex}), std::move(speakers)});
  return vbox({std::move(speakers), playing_panel(m, p)});
}

}  // namespace huysync::ctl::view
