#include "ui_view.hpp"

#include <algorithm>
#include <cmath>

#include "ui_view_parts.hpp"

namespace huysync::ctl {
namespace view {

using namespace ftxui;

Element label(std::string s, const Palette& p) { return text(std::move(s)) | color(p.dim); }

Element cell(Element e, int width) { return std::move(e) | size(WIDTH, EQUAL, width); }

Element right(std::string s, int width) { return cell(hbox({filler(), text(std::move(s))}), width); }

Element panel(const std::string& title, Element content, const Palette& p) {
  // The colour of the whole box is the frame's; the content and the title then set their own.
  return window(text(" " + title + " ") | bold | color(p.accent),
                std::move(content) | color(Color::Default)) |
         color(p.faint);
}

Element marker(bool selected, const Palette& p) {
  return text(selected ? "▌ " : "  ") | color(selected ? p.lag : p.faint);
}

Element state_dot(const std::string& state, const Palette& p) {
  const bool settling = state == "degraded" || state == "starting" || state == "syncing";
  return text("● ") | color(state == "locked" ? p.good : settling ? p.warn : p.bad);
}

Element keys(std::initializer_list<std::pair<const char*, const char*>> pairs, const Palette& p) {
  Elements out;
  for (const auto& [key, what] : pairs) {
    out.push_back(hbox({text(std::string(" ") + key) | bold, label(std::string(" ") + what + " ", p)}));
  }
  return hflow(std::move(out));  // onto a second line when the terminal is narrow
}

std::string shown_name(const std::string& name, const std::string& id, std::size_t width) {
  return clip(clean(name.empty() ? id : name), width);
}

std::string signed_fixed(double value, int decimals) {
  return std::string(value >= 0 ? "+" : "") + fixed(value, decimals);
}

double volume_fraction(double gain) {
  const double top = UiModel::gain_to_db(UiModel::kMaxGain);
  return (UiModel::gain_to_db(gain) - UiModel::kSilentDb) / (top - UiModel::kSilentDb);
}

std::string volume_text(double gain) {
  const double db = UiModel::gain_to_db(gain);
  return db <= UiModel::kSilentDb ? std::string("silent") : signed_fixed(db, 1) + " dB";
}

namespace {

Element sync_summary(const UiModel& m, const Palette& p) {
  const api::Json sync = json_object(m.group(), "sync");
  const std::string verdict = json_text(sync, "verdict", "idle");
  if (verdict == "idle") return hbox({text("● ") | color(p.dim), label("idle", p)});
  const Color c = verdict == "in_sync" ? p.good : verdict == "acceptable" ? p.warn : p.bad;
  return hbox({text("● ") | color(c), text(fixed(json_number(sync, "skew_ms"), 2) + " ms")});
}

Element top_bar(const UiModel& m, const Palette& p, UiHits& hits) {
  Elements row{text(" HuygenSync ") | bold | color(p.accent)};
  for (std::size_t i = 0; i < kUiScreens; ++i) {
    const auto screen = static_cast<UiScreen>(i);
    Element tab = text(" " + std::string(to_string(screen)) + " ");
    tab = screen == m.screen() ? std::move(tab) | bold | color(p.accent) | inverted
                               : std::move(tab) | color(p.dim);
    row.push_back(std::move(tab) | reflect(hits.tabs[i]));
  }
  row.push_back(filler());
  row.push_back(sync_summary(m, p));
  // Five tabs, the sync figure and the volume fit 80 columns.
  row.push_back(label(" vol ", p));
  row.push_back(slider(volume_fraction(m.master_gain()), 8, p.accent, p) | reflect(hits.master));
  row.push_back(right(volume_text(m.master_gain()), 8));
  row.push_back(text(" "));
  return hbox(std::move(row));
}

Element footer(const UiModel& m, const Palette& p) {
  Element help;
  if (m.screen() == UiScreen::kTune) {
    help = keys({{"←→", "lag"},
                 {"⇧←→", "×5"},
                 {"↑↓", "output"},
                 {"1-4", "step"},
                 {"m", "mute"},
                 {"s", "solo"},
                 {"0", "zero"},
                 {"u", "undo"},
                 {"c", "click"},
                 {"Tab", "screen"},
                 {"q", "quit"}},
                p);
  } else if (m.screen() == UiScreen::kEq) {
    help = keys({{"←→", "band"},
                 {"↑↓", "gain"},
                 {", .", "frequency"},
                 {"w n", "width"},
                 {"t", "type"},
                 {"a", "add"},
                 {"d", "delete"},
                 {"p", "preset"},
                 {"space", "A/B"},
                 {"c v", "copy paste"},
                 {"g", "group"},
                 {"h l", "crossover"},
                 {"x", "slope"},
                 {"r", "role"},
                 {"j k", "output"},
                 {"q", "quit"}},
                p);
  } else if (m.screen() == UiScreen::kDevices) {
    help = keys({{"↑↓", "device"},
                 {"a", "add"},
                 {"r", "remove"},
                 {"s", "scan"},
                 {"p", "pair"},
                 {"c", "connect"},
                 {"d", "disconnect"},
                 {"t", "trust"},
                 {"f", "forget"},
                 {"A", "auto-join"},
                 {"g", "refresh"},
                 {"q", "quit"}},
                p);
  } else if (m.screen() == UiScreen::kMixer) {
    help = keys({{"←→", "adjust"},
                 {"⇧←→", "×5"},
                 {"↑↓", "output"},
                 {"v", "volume"},
                 {"b", "balance"},
                 {"x", "matrix"},
                 {"r", "route"},
                 {"i", "polarity"},
                 {"m", "mute"},
                 {"s", "solo"},
                 {"0", "reset"},
                 {"q", "quit"}},
                p);
  } else {
    help = keys({{"↑↓", "output"},
                 {"←→", "volume"},
                 {"m", "mute"},
                 {"s", "solo"},
                 {"[ ]", "volume"},
                 {"1-9", "scene"},
                 {"n", "night"},
                 {"u", "loudness"},
                 {"z", "sleep"},
                 {"Tab F1-F5", "screen"},
                 {"q", "quit"}},
                p);
  }
  return vbox({std::move(help), text(" " + clean(m.message())) | color(p.warn)});
}

bool inside(const Box& box, const Mouse& mouse) { return box.Contain(mouse.x, mouse.y); }

template <typename Boxes>
int index_under(const Boxes& boxes, const Mouse& mouse) {
  for (std::size_t i = 0; i < boxes.size(); ++i) {
    if (inside(boxes[i], mouse)) return static_cast<int>(i);
  }
  return -1;
}

bool on_wheel(UiModel& m, const UiHits& h, const Mouse& mouse, int steps) {
  if (inside(h.master, mouse)) {
    m.adjust_master(steps);
  } else if (const int control = index_under(h.controls, mouse); control >= 0) {
    m.focus(static_cast<MixControl>(control));
    m.adjust(steps);
  } else if (const int band = index_under(h.bands, mouse); band >= 0) {
    m.select_band(static_cast<std::size_t>(band));
    m.adjust(steps);
  } else if (const int output = index_under(h.outputs, mouse);
             output >= 0 && (m.screen() == UiScreen::kMixer || m.screen() == UiScreen::kTune)) {
    m.select(static_cast<std::size_t>(output));
    m.adjust(steps);
  } else {
    return false;
  }
  return true;
}

}  // namespace
}  // namespace view

ftxui::Element render_ui(const UiModel& m, const Palette& p, UiHits& hits) {
  using namespace ftxui;
  const Box empty{1, 0, 1, 0};
  hits.tabs.fill(empty);
  hits.controls.fill(empty);
  hits.master = empty;
  hits.outputs.assign(m.outputs().size(), empty);
  hits.bands.clear();
  hits.devices.clear();
  Element body = m.screen() == UiScreen::kMixer     ? view::mixer_screen(m, p, hits)
                 : m.screen() == UiScreen::kTune    ? view::tune_screen(m, p, hits)
                 : m.screen() == UiScreen::kEq      ? view::eq_screen(m, p, hits)
                 : m.screen() == UiScreen::kDevices ? view::devices_screen(m, p, hits)
                                                    : view::dashboard_screen(m, p, hits);
  if (m.outputs().empty() && m.screen() != UiScreen::kDevices) {
    body = vbox(
        {text(""), text("  no outputs in the group: add some on the Devices screen (F5)") | color(p.warn)});
  }
  return vbox(
      {view::top_bar(m, p, hits), separator() | color(p.faint), std::move(body) | flex, view::footer(m, p)});
}

bool on_mouse(UiModel& m, const UiHits& h, const ftxui::Mouse& mouse) {
  using ftxui::Mouse;
  const int fast = mouse.shift ? UiModel::kFast : 1;
  if (mouse.button == Mouse::WheelUp) return view::on_wheel(m, h, mouse, fast);
  if (mouse.button == Mouse::WheelDown) return view::on_wheel(m, h, mouse, -fast);
  if (mouse.button != Mouse::Left || mouse.motion != Mouse::Pressed) return false;
  if (const int tab = view::index_under(h.tabs, mouse); tab >= 0) {
    m.show(static_cast<UiScreen>(tab));
  } else if (const int control = view::index_under(h.controls, mouse); control >= 0) {
    m.focus(static_cast<MixControl>(control));
  } else if (const int band = view::index_under(h.bands, mouse); band >= 0) {
    m.select_band(static_cast<std::size_t>(band));
  } else if (const int output = view::index_under(h.outputs, mouse); output >= 0) {
    m.select(static_cast<std::size_t>(output));
  } else if (const int row = view::index_under(h.devices, mouse); row >= 0) {
    m.select_device(static_cast<std::size_t>(row));
  } else {
    return false;
  }
  return true;
}

}  // namespace huysync::ctl
