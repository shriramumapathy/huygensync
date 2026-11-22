// 'huysyncctl ui', EQ: what each output plays of each frequency, drawn, and the bands that shape it.
#include <algorithm>
#include <cmath>

#include "huysync/dsp/response.hpp"

#include "ui_layout_map.hpp"
#include "ui_view_parts.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

constexpr int kCurveCells = 48;  // with the list of outputs beside it this fits 80 columns
constexpr int kCurveRows = 9;
constexpr double kTopDb = 12.0;
constexpr double kBottomDb = -24.0;
constexpr double kLowHz = 20.0;
constexpr double kHighHz = 20000.0;

std::string corner_text(float hz) { return hz <= 0.0F ? std::string("off") : hz_text(hz); }

Element strip(const EqOutput& o, bool selected, const Palette& p) {
  Element name = text(shown_name(o.name, o.id, 19));
  if (selected) name = std::move(name) | bold;
  return vbox({hbox({marker(selected, p), std::move(name)}),
               hbox({marker(selected, p), label(clean(o.role) + "  ", p),
                     o.eq.bypass ? text("bypassed") | color(p.warn) : label(clean(o.eq.preset), p)}),
               text("")});
}

// Where `hz` falls among the points of the curve.
int point_of(double hz, int points) {
  const double at = std::log(hz / kLowHz) / std::log(kHighHz / kLowHz);
  return std::clamp(static_cast<int>(std::lround(at * (points - 1))), 0, points - 1);
}

Element curve(const UiModel& m, const EqEdit* e, const Palette& p) {
  const int points = kCurveCells * 2;
  const auto hz = dsp::log_spaced(kLowHz, kHighHz, static_cast<std::size_t>(points));
  const auto db = m.eq().response_db(m.selected(), hz);
  int mark = -1;
  if (e != nullptr && m.eq().band() < e->bands.size()) {
    mark = point_of(e->bands[m.eq().band()].frequency_hz, points);
  }
  std::string scale(static_cast<std::size_t>(kCurveCells), ' ');
  const auto place = [&scale](double at_hz, std::string_view name) {
    const auto x = static_cast<std::size_t>(point_of(at_hz, kCurveCells));
    if (x + name.size() <= scale.size()) scale.replace(x, name.size(), name);
  };
  place(20.0, "20");
  place(100.0, "100");
  place(1000.0, "1k");
  place(10000.0, "10k Hz");
  Elements side;
  for (int r = 0; r < kCurveRows; ++r) {
    // One row is 4 dB: +12 at the top, 0 on the fourth, -24 at the bottom.
    side.push_back(right(r == 0 ? "+12" : r == 3 ? "0" : r == kCurveRows - 1 ? "-24" : "", 4) | color(p.dim));
  }
  return vbox({hbox({vbox(std::move(side)), text(" "),
                     response_curve(db, kTopDb, kBottomDb, kCurveRows, mark, p) |
                         size(WIDTH, EQUAL, kCurveCells) | size(HEIGHT, EQUAL, kCurveRows)}),
               hbox({text("     "), text(scale) | color(p.dim)})});
}

Element band_rows(const UiModel& m, const EqEdit& e, const Palette& p, UiHits& hits) {
  Elements rows{
      hbox({cell(label("   #", p), 6), cell(label("type", p), 11), right("frequency", 10) | color(p.dim),
            right("gain", 10) | color(p.dim), right("width Q", 9) | color(p.dim)})};
  hits.bands.assign(e.bands.size(), Box{1, 0, 1, 0});
  for (std::size_t i = 0; i < e.bands.size(); ++i) {
    const auto& b = e.bands[i];
    const bool on = i == m.eq().band();
    const bool pass = b.type == dsp::BandType::kLowPass || b.type == dsp::BandType::kHighPass;
    Element row = hbox(
        {text(on ? " ▸ " : "   ") | color(p.accent), cell(text(std::to_string(i + 1)), 3),
         cell(text(std::string(dsp::to_string(b.type))), 11), right(hz_text(b.frequency_hz), 10),
         right(pass ? std::string("-") : signed_fixed(b.gain_db, 1) + " dB", 10), right(fixed(b.q, 2), 9)});
    if (on) row = std::move(row) | bold;
    rows.push_back(std::move(row) | reflect(hits.bands[i]));
  }
  if (e.bands.empty()) rows.push_back(label("   no bands: 'a' adds one, 'p' takes a preset", p));
  return vbox(std::move(rows));
}

Element detail(const UiModel& m, const Palette& p, UiHits& hits) {
  const EqModel& eq = m.eq();
  const EqEdit* e = eq.edit(m.selected());
  const bool group = eq.target() == EqTarget::kGroup;
  const auto choice = [&p](const char* name, bool on) {
    return on ? text(std::string(" ") + name + " ") | bold | color(p.accent) | inverted
              : text(std::string(" ") + name + " ") | color(p.dim);
  };
  Elements rows{hbox({label("   equaliser of ", p), choice("this output", !group), text(" "),
                      choice("the group", group)}),
                curve(m, e, p)};
  if (m.selected() < eq.outputs().size()) {
    const EqOutput& o = eq.outputs()[m.selected()];
    rows.push_back(hbox({label("   high-pass ", p), text(corner_text(o.crossover.high_pass_hz)),
                         label("  low-pass ", p), text(corner_text(o.crossover.low_pass_hz)),
                         label("  slope ", p), text(std::to_string(o.crossover.slope_db) + " dB/oct")}));
    rows.push_back(hbox({label("   role ", p), text(clean(o.role)), label("  preset ", p),
                         text(e != nullptr ? clean(e->preset) : std::string()), label("  A/B ", p),
                         e != nullptr && e->bypass ? text("BYPASSED") | color(p.warn) : text("playing")}));
  }
  if (e != nullptr) rows.push_back(band_rows(m, *e, p, hits));
  return vbox(std::move(rows));
}

}  // namespace

Element eq_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  const auto& outputs = m.eq().outputs();
  Elements strips;
  for (std::size_t i = 0; i < outputs.size(); ++i) {
    Element s = strip(outputs[i], i == m.selected(), p);
    strips.push_back(i < hits.outputs.size() ? std::move(s) | reflect(hits.outputs[i]) : std::move(s));
  }
  // Where the outputs stand for their roles (P26), under the list, once there are two to place.
  if (outputs.size() >= 2) {
    std::vector<std::string> roles;
    for (const auto& o : outputs) roles.push_back(o.role);
    Elements map;
    for (const auto& line : layout_map(roles)) map.push_back(label(line, p));
    strips.push_back(label(" where they stand", p));
    strips.push_back(vbox(std::move(map)));
  }
  Elements columns{panel("Outputs", vbox(std::move(strips)), p) | size(WIDTH, EQUAL, 34)};
  if (m.selected() < outputs.size()) {
    const auto& o = outputs[m.selected()];
    columns.push_back(panel(shown_name(o.name, o.id, 40), detail(m, p, hits), p) | xflex);
  }
  return hbox(std::move(columns));
}

Element sound_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  const SoundModel& s = m.sound();
  std::string scenes;
  for (const auto& n : s.scenes()) scenes += (scenes.empty() ? "" : "  ") + clean(n);
  const auto on_off = [&](bool on) { return on ? text("on") | color(p.good) : label("off", p); };
  Element listening =
      hbox({label(" scene ", p),
            text(s.scene().empty() ? std::string("-") : clip(clean(s.scene()), 20)) | bold |
                color(s.crossfading() ? p.warn : p.value),
            label("  (s: next" + (scenes.empty() ? std::string(")") : ": " + clip(scenes, 40) + ")"), p),
            filler(), label("night ", p), on_off(s.night()), label("  loudness ", p), on_off(s.loudness()),
            label("  dialogue ", p), on_off(s.dialogue()), label("  mono ", p), on_off(s.mono()), text(" ")});
  // One line above the equalizer, so it stays when the terminal is short.
  return vbox({std::move(listening), eq_screen(m, p, hits)});
}

}  // namespace huysync::ctl::view
