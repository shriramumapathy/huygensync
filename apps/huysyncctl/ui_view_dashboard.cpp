// 'huysyncctl ui', Now: how in sync the zone is (the halo, the spread over the last minute), what plays
// and how the engine runs, and every speaker with its sync lane, volume and battery.
#include <algorithm>
#include <cmath>

#include "huysync/api/source_words.hpp"

#include "ui_view_parts.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

// How an output is linked, from the backend its id starts with.
std::string link_of(const std::string& id) {
  const std::string prefix = id.substr(0, id.find(':'));
  if (prefix == "bluealsa") return "bt";
  if (prefix == "alsa") return "wired";
  if (prefix == "webaudio") return "phone";
  return clip(prefix, 7);
}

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
                      : spread <= 3.0 ? "Drifting"
                                      : "Out of sync";
  std::string why;
  if (n == 0) {
    why = "Add speakers on Speakers (2).";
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
  Element side =
      vbox({hbox({text(std::string(sym) + " " + title) | bold | color(n == 0 ? p.dim : tone)}),
            paragraph(why) | color(p.value), hbox({text("━━ ") | color(p.good), label("together zone", p)}),
            text(""), label("spread, last minute", p), braille_spread(m.spread_history(), 20, 2, 12.0, p),
            hbox({label("60 s ago", p), filler(), label("now", p)})}) |
      size(WIDTH, EQUAL, 21);
  return panel("Sync", hbox({std::move(halo) | size(WIDTH, EQUAL, 21), text(" "), std::move(side)}), p);
}

Element engine_panel(const UiModel& m, const Palette& p) {
  const api::Json& e = m.engine();
  const bool active = e.contains("source_active") && e["source_active"].is_boolean() && e["source_active"];
  const SoundModel& s = m.sound();
  const auto row = [&](const char* key, std::string value, std::string note) {
    return hbox(
        {cell(label(key, p), 10), text(clip(clean(value), 22)), text("  "), label(clip(note, 18), p)});
  };
  std::vector<std::string> on;
  if (s.night()) on.push_back("night");
  if (s.loudness()) on.push_back("loudness " + signed_fixed(s.loudness_gain_db(), 1) + " dB");
  if (s.dialogue()) on.push_back("dialogue");
  if (s.mono()) on.push_back("mono");
  std::string listening;
  for (const auto& x : on) listening += (listening.empty() ? "" : ", ") + x;
  Elements rows{
      row("source", api::source_words(json_text(e, "source")), active ? "playing" : "silent"),
      row("scene", s.scene().empty() ? "-" : s.scene(), s.crossfading() ? "crossfading" : ""),
      row("listening", listening.empty() ? "plain" : listening, ""),
      row("latency", json_text(e, "latency_mode", "-"),
          "group " + fixed(json_number(e, "group_latency_ms"), 0) + " ms"),
      row("ingest", "fill " + fixed(json_number(e, "ring_fill_ms"), 0) + " ms",
          "trim " + signed_fixed(json_number(e, "ingest_trim_ppm"), 1) + " ppm"),
  };
  if (e.contains("lipsync_ms"))
    rows.push_back(row("lip sync", "picture waits " + fixed(json_number(e, "lipsync_ms"), 0) + " ms", ""));
  rows.push_back(row(
      "sleep",
      s.sleep_remaining_s() > 0.0 ? fixed(std::ceil(s.sleep_remaining_s() / 60.0), 0) + " min" : "off", ""));
  return panel("Source and engine", vbox(std::move(rows)), p);
}

Element speaker_header(const Palette& p) {
  return hbox({text("  "), cell(label("NAME", p), 24), cell(label("LINK", p), 7),
               right("LAG", 6) | color(p.dim), right("OFFSET", 8) | color(p.dim), text("  "),
               cell(label("−5        0        +5", p), 23), cell(label(" VOLUME", p), 11),
               right("BATT", 5) | color(p.dim)});
}

Element speaker_row(const UiModel& m, const UiOutput& o, bool selected, const Palette& p, Color tone) {
  const bool off = std::abs(o.error_ms) > 1.0;
  Element name = text(shown_name(o.name, o.id, 21));
  if (selected) name = std::move(name) | bold;
  Element volume = o.muted ? text(" ∅ muted") | color(p.dim)
                           : hbox({text(" "), slider(volume_fraction(o.gain), 8, p.accent, p)});
  Elements line{marker(selected, p),
                text(off ? "⚠ " : "✓ ") | color(off ? tone : p.good),
                cell(std::move(name), 22),
                cell(label(link_of(o.id), p), 7),
                right(fixed(o.lag_ms, 0), 6) | color(p.dim),
                right(signed_fixed(o.error_ms, 2), 8) | color(off ? tone : p.value),
                text("  "),
                sync_lane(o.error_ms, 21, tone, p) | size(WIDTH, EQUAL, 23),
                cell(std::move(volume), 11),
                right(o.battery < 0 ? "-" : std::to_string(o.battery) + "%", 5) |
                    color(o.battery >= 0 && o.battery < 25 ? p.warn : p.dim)};
  Element row = hbox(std::move(line));
  if (!selected) return row;
  // The selected speaker opens: its clock and how its lag was found, and what the keys do to it.
  Elements more{text("      "),
                label("clock " + signed_fixed(o.trim_ppm, 1) + " ppm · " +
                          (o.lag_source.empty() ? std::string("-") : clean(o.lag_source)),
                      p),
                filler()};
  for (const auto& [k, what] : {std::pair<std::string, std::string>{"r", "measure"},
                                {"m", o.muted ? "unmute" : "mute"},
                                {"x", m.confirming_remove() ? "again: remove" : "remove"},
                                {"⏎", "details"}}) {
    more.push_back(text("[" + k + "]") | bold | color(p.accent));
    more.push_back(text(what + " ") | color(p.value));
  }
  return vbox({std::move(row), hbox(std::move(more))});
}

}  // namespace

Element now_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  std::vector<double> errors;
  for (const auto& o : m.outputs()) errors.push_back(o.error_ms);
  const Color tone = tone_for(spread_of(errors), p);
  Elements rows{speaker_header(p)};
  for (std::size_t i = 0; i < m.outputs().size(); ++i) {
    rows.push_back(speaker_row(m, m.outputs()[i], i == m.selected(), p, tone) | reflect(hits.outputs[i]));
  }
  rows.push_back(label("  ⊞ add a speaker on Speakers (2)", p));
  const std::string zone = m.zone() == "main" ? std::string("the main zone") : clean(m.zone());
  return vbox({hbox({sync_panel(m, p), engine_panel(m, p) | xflex}),
               panel("Speakers in " + zone, vbox(std::move(rows)), p)});
}

}  // namespace huysync::ctl::view
