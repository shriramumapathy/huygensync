// 'huysyncctl ui', Tune: the lag of each output, set by ear.
#include <algorithm>

#include "ui_view_parts.hpp"
#include "ui_words.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

Element block(const TuneOutput& o, bool selected, double scale, double slowest_ms, const Palette& p) {
  Element name = text(shown_name(o.name, o.id, 32)) | color(p.value);
  if (selected) name = std::move(name) | bold;
  const std::string note = o.target_ms ? "sending…" : lag_source_text(o.lag_source);
  Elements rows{
      hbox({marker(selected, p), std::move(name), label("  " + kind_word(o.id, o.name), p), filler(),
            o.muted ? text("muted  ") | bold | color(p.warn) : text(""), state_dot(o.state, p),
            label(state_word(o.state), p), text(" ")}),
      hbox({marker(selected, p), label("lag   ", p),
            slider(o.shown_ms() / scale, 40, selected ? p.lag : p.dim, p),
            right(fixed(o.shown_ms(), 0) + " ms", 10) | bold | color(selected ? p.accent : p.value),
            label("  " + note, p),
            label("   held back " + fixed(std::max(0.0, slowest_ms - o.shown_ms()), 0) + " ms", p)})};
  if (selected) {
    Elements live{marker(selected, p), label("now   ", p),
                  text(sparkline(o.history, 16, 5.0)) | color(p.good),
                  label("  " + signed_fixed(o.error_ms, 2) + " ms from the others", p)};
    if (o.xruns > 0)
      live.push_back(text("   " + std::to_string(o.xruns) + (o.xruns == 1 ? " dropout" : " dropouts")) |
                     color(p.warn));
    rows.push_back(hbox(std::move(live)));
  }
  rows.push_back(text(""));
  return vbox(std::move(rows));
}

Element steps(const TuneModel& t, double scale, const Palette& p) {
  Elements row{label(" step ", p)};
  for (const double step : TuneModel::kSteps) {
    const bool on = step == t.step_ms();
    const std::string value = fixed(step, 0);
    row.push_back(on ? text(" [" + value + "] ") | bold | color(p.accent) : label("  " + value + "  ", p));
  }
  row.push_back(label("ms      bar: 0 to " + fixed(scale, 0) + " ms", p));
  return hbox(std::move(row));
}

}  // namespace

Element tune_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  const TuneModel& t = m.tune();
  const double scale = lag_bar_scale(t.outputs());
  double slowest = 0.0;
  for (const auto& o : t.outputs()) slowest = std::max(slowest, o.shown_ms());
  Elements rows;
  for (std::size_t i = 0; i < t.outputs().size(); ++i) {
    Element b = block(t.outputs()[i], i == t.selected(), scale, slowest, p);
    rows.push_back(i < hits.outputs.size() ? std::move(b) | reflect(hits.outputs[i]) : std::move(b));
  }
  if (rows.empty()) rows.push_back(label("No speakers in this zone: add some on Speakers (2).", p));
  rows.push_back(steps(t, scale, p));
  return vbox({panel("Tune by ear  · c plays clicks", vbox(std::move(rows)), p),
               hbox({label(" Raise the lag of the speaker you hear ", p),
                     text("last") | bold | color(p.value), label(" until both land together.", p)})});
}

}  // namespace huysync::ctl::view
