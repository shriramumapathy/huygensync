// 'huysyncctl ui', Mixer: how much of what leaves each output.
#include <algorithm>
#include <cmath>

#include "ui_view_parts.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

Element flags(const UiOutput& o, const Palette& p) {
  const auto flag = [&p](const char* letter, bool on, Color c) {
    return text(letter) | (on ? bold : nothing) | color(on ? c : p.faint);
  };
  return hbox({flag("M", o.muted, p.warn), text(" "), flag("S", o.solo, p.accent), text(" "),
               flag("ø", o.inverted, p.lag)});
}

Element strip(const UiOutput& o, bool selected, const Palette& p) {
  Element name = text(shown_name(o.name, o.id, 13));
  if (selected) name = std::move(name) | bold;
  const double peak = std::max(o.peak_db[0], o.peak_db[1]);
  const double hold = std::max(o.peak_hold_db[0], o.peak_hold_db[1]);
  return vbox({hbox({marker(selected, p), cell(std::move(name), 14), flags(o, p), text("  "),
                     label(clean(o.route), p)}),
               hbox({marker(selected, p), slider(volume_fraction(o.gain), 12, selected ? p.accent : p.dim, p),
                     right(volume_text(o.gain), 10), text("  "), meter_bar(peak, hold, 6, p)}),
               text("")});
}

// One adjustable line: a mark when the keys act on it, its name, and what shows its value.
Element control_row(const UiModel& m, MixControl c, const char* name, Element body, const Palette& p,
                    UiHits& hits) {
  const bool on = m.control() == c;
  return hbox({text(on ? " ▸ " : "   ") | color(p.accent),
               cell(text(name) | (on ? bold : nothing) | color(on ? Color(Color::Default) : p.dim), 9),
               std::move(body)}) |
         reflect(hits.controls[static_cast<std::size_t>(c)]);
}

std::string balance_text(double b) {
  if (std::fabs(b) < 0.005) return "centre";
  return std::string(b < 0 ? "L " : "R ") + fixed(std::fabs(b), 2);
}

Element matrix_cell(const UiModel& m, const UiOutput& o, MixControl c, const Palette& p, UiHits& hits) {
  const auto i = static_cast<std::size_t>(c) - static_cast<std::size_t>(MixControl::kLL);
  Element e = right(fixed(o.matrix[i], 2), 7);
  e = m.control() == c ? std::move(e) | bold | color(p.accent) | inverted : std::move(e);
  return hbox({text("  "), std::move(e) | reflect(hits.controls[static_cast<std::size_t>(c)]), text(" ")});
}

Element matrix_block(const UiModel& m, const UiOutput& o, const Palette& p, UiHits& hits) {
  const bool on = m.control() >= MixControl::kLL;
  return vbox(
      {hbox({text(on ? " ▸ " : "   ") | color(p.accent),
             cell(text("matrix") | (on ? bold : nothing) | color(on ? Color(Color::Default) : p.dim), 12),
             right("from L", 10) | color(p.dim), right("from R", 10) | color(p.dim)}),
       hbox({cell(label("     to left", p), 15), matrix_cell(m, o, MixControl::kLL, p, hits),
             matrix_cell(m, o, MixControl::kLR, p, hits)}),
       hbox({cell(label("     to right", p), 15), matrix_cell(m, o, MixControl::kRL, p, hits),
             matrix_cell(m, o, MixControl::kRR, p, hits)})});
}

Element level_row(const char* side, const UiOutput& o, std::size_t c, const Palette& p) {
  return hbox({label(std::string("   ") + side + " ", p), meter_bar(o.peak_db[c], o.peak_hold_db[c], 28, p),
               right(db_text(o.peak_db[c]), 10)});
}

Element detail(const UiModel& m, const UiOutput& o, const Palette& p, UiHits& hits) {
  const bool limiting = o.limiter_db < -0.5;
  Elements rows{
      control_row(m, MixControl::kVolume, "volume",
                  hbox({slider(volume_fraction(o.gain), 22, p.accent, p), right(volume_text(o.gain), 10)}), p,
                  hits),
      control_row(m, MixControl::kBalance, "balance",
                  hbox({centre_slider(o.balance, 23, p.accent, p), right(balance_text(o.balance), 9)}), p,
                  hits),
      text(""),
      matrix_block(m, o, p, hits),
      text(""),
      hbox({label("   route ", p), text(clean(o.route)), label("    polarity ", p),
            text(o.inverted ? "inverted ø" : "normal") | color(o.inverted ? p.lag : Color(Color::Default)),
            o.muted ? text("    MUTED") | color(p.warn) : text(""),
            o.solo ? text("    SOLO") | color(p.accent) : text("")}),
      text(""),
      level_row("L", o, 0, p),
      level_row("R", o, 1, p),
      hbox({label("   rms L ", p), text(db_text(o.rms_db[0])), label("  R ", p), text(db_text(o.rms_db[1])),
            label("  lim ", p),
            text(fixed(o.limiter_db, 1) + " dB") | color(limiting ? p.warn : Color(Color::Default))}),
      text(""),
      hbox({text("   "), spectrum(o.spectrum_db, m.spectrum_hz(), 4, 1, p)}),
  };
  return vbox(std::move(rows));
}

}  // namespace

Element mixer_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  Elements strips;
  for (std::size_t i = 0; i < m.outputs().size(); ++i) {
    strips.push_back(strip(m.outputs()[i], i == m.selected(), p) | reflect(hits.outputs[i]));
  }
  Elements columns{panel("Outputs", vbox(std::move(strips)), p) | size(WIDTH, EQUAL, 34)};
  if (m.selected() < m.outputs().size()) {
    const UiOutput& o = m.outputs()[m.selected()];
    columns.push_back(panel(shown_name(o.name, o.id, 40), detail(m, o, p, hits), p) | xflex);
  }
  return hbox(std::move(columns));
}

Element details_screen(const UiModel& m, const Palette& p, UiHits& hits) { return mixer_screen(m, p, hits); }

}  // namespace huysync::ctl::view
