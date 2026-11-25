#include "ui_view.hpp"

#include <algorithm>
#include <cmath>

#include "huysync/api/source_words.hpp"

#include "ui_view_parts.hpp"

namespace huysync::ctl {
namespace view {

using namespace ftxui;

Element label(std::string s, const Palette& p) { return text(std::move(s)) | color(p.dim); }

Element cell(Element e, int width) { return std::move(e) | size(WIDTH, EQUAL, width); }

Element right(std::string s, int width) { return cell(hbox({filler(), text(std::move(s))}), width); }

Element panel(const std::string& title, Element content, const Palette& p) {
  // The frame is a faint rule; the title is bold in the value colour (a title is not a control, so not
  // the accent); the content is in the value colour unless it sets its own.
  return window(text(" " + title + " ") | bold | color(p.value), std::move(content) | color(p.value)) |
         color(p.faint);
}

Element marker(bool selected, const Palette& p) {
  return text(selected ? "▌ " : "  ") | color(selected ? p.lag : p.faint);
}

Element state_dot(const std::string& state, const Palette& p) {
  const bool settling = state == "degraded" || state == "starting" || state == "syncing";
  return text("● ") | color(state == "locked" ? p.good : settling ? p.warn : p.bad);
}

Element keys(std::initializer_list<std::pair<std::string_view, std::string_view>> pairs, const Palette& p) {
  Elements out;
  for (const auto& [key, what] : pairs) {
    out.push_back(hbox(
        {text(" " + std::string(key)) | bold | color(p.value), label(" " + std::string(what) + " ", p)}));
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

// The live figure: how far apart the speakers are, with its sign, and the microphone while it listens.
Element sync_figure(const UiModel& m, const Palette& p) {
  std::vector<double> errors;
  for (const auto& o : m.outputs()) errors.push_back(o.error_ms);
  const double spread = spread_of(errors);
  const api::Json heal = json_object(m.group(), "self_heal");
  const Element mic = heal.contains("listening") && heal["listening"].is_string()
                          ? text("  ◉ mic listening") | color(p.accent)
                          : text("");
  if (errors.empty()) return hbox({text("· ") | color(p.dim), label("no speakers", p), mic});
  const Color c = spread <= 1.0 ? p.good : spread <= 3.0 ? p.warn : p.bad;
  const char* sym = spread <= 1.0 ? "✓ " : spread <= 3.0 ? "⚠ " : "✗ ";
  return hbox({text(sym + fixed(spread, 2) + " ms") | bold | color(c), mic});
}

// The board's header: the mark, the six sections, the live figure and the volume; under it the zone,
// how many speakers, what plays and the scene.
Element top_bar(const UiModel& m, const Palette& p, UiHits& hits) {
  static constexpr const char* kGlyphs[kUiTabs] = {"⌂", "◉", "≋", "⨀", "⇥", "⊛"};
  Elements row{text(" ┣━┫ ") | bold | color(p.value), text("huygensync ") | bold | color(p.value)};
  const UiScreen at = m.screen() == UiScreen::kMixer ? UiScreen::kNow : m.screen();
  for (std::size_t i = 0; i < kUiTabs; ++i) {
    const auto screen = static_cast<UiScreen>(i);
    Element tab = text(" " + std::string(kGlyphs[i]) + " " + std::string(to_string(screen)) + " ");
    // The current section is the accent, bold and underlined: the place the keys act on.
    tab = screen == at ? std::move(tab) | bold | underlined | color(p.accent) : std::move(tab) | color(p.dim);
    row.push_back(std::move(tab) | reflect(hits.tabs[i]));
  }
  row.push_back(filler());
  row.push_back(sync_figure(m, p));
  row.push_back(text(" "));
  const std::size_t n = m.outputs().size();
  const SoundModel& s = m.sound();
  std::string about = std::to_string(n) + (n == 1 ? " speaker" : " speakers");
  if (const std::string src = json_text(m.engine(), "source"); !src.empty())
    about += ", " + clean(api::source_words(src));
  if (!s.scene().empty()) about += ", " + clean(s.scene()) + " scene";
  if (m.screen() == UiScreen::kMixer && m.selected() < n) {
    const UiOutput& o = m.outputs()[m.selected()];
    about += "   ▸ details of " + shown_name(o.name, o.id, 30) + " (Esc: back)";
  }
  // The mark's two bobs under its beam, in the colour of the sync level (grey with no speakers).
  std::vector<double> errors;
  for (const auto& o : m.outputs()) errors.push_back(o.error_ms);
  const double spread = spread_of(errors);
  const Color level = errors.empty() ? p.dim : spread <= 1.0 ? p.good : spread <= 3.0 ? p.warn : p.bad;
  Elements second{
      text(" ◉ ◉") | color(level),
      text(" ◫ ") | color(p.dim),
      text(m.zone() == "main" ? std::string("Main zone") : clean(m.zone())) | bold | color(p.value),
      label("  " + about, p),
      filler(),
      label("vol ", p),
      slider(volume_fraction(m.master_gain()), 10, p.accent, p) | reflect(hits.master),
      right(volume_text(m.master_gain()), 9),
      text(" ")};
  return vbox({hbox(std::move(row)), hbox(std::move(second))});
}

// The command line, and what the last command answered, over the bottom of any screen.
Element command_area(const UiModel& m, const Palette& p) {
  const CommandLine& c = m.command();
  Elements out;
  if (!c.output().empty()) {
    Elements lines;
    constexpr std::size_t kShown = 9;  // the screen keeps most of the terminal
    for (std::size_t i = 0; i < c.output().size() && i < kShown; ++i)
      lines.push_back(text(clean(c.output()[i])));
    if (c.output().size() > kShown)
      lines.push_back(
          label("… " + std::to_string(c.output().size() - kShown) + " more lines (Esc closes)", p));
    out.push_back(panel(": " + clip(clean(c.title()), 60), vbox(std::move(lines)), p) |
                  size(HEIGHT, LESS_THAN, static_cast<int>(kShown) + 3));
  }
  if (c.active())
    out.push_back(
        hbox({text(" :") | bold | color(p.accent), text(clean(c.text())), text("▏") | color(p.accent)}));
  return vbox(std::move(out));
}

Element footer(const UiModel& m, const Palette& p) {
  Element help;
  if (m.command().active()) {
    help = keys({{"Enter", "run"},
                 {"Tab", "complete"},
                 {"↑↓", "earlier"},
                 {"Esc", "close"},
                 {"help", "every command"}},
                p);
  } else if (m.screen() == UiScreen::kTune) {
    help = keys({{"tab 1-6", "section"},
                 {"j k", "speaker"},
                 {"h l", "lag"},
                 {"H L", "×5"},
                 {", .", "step"},
                 {"m", "mute"},
                 {"s", "solo"},
                 {"0", "zero"},
                 {"u", "undo"},
                 {"c", "clicks"},
                 {"o", "more"},
                 {":", "command"},
                 {"q", "quit"}},
                p);
  } else if (m.screen() == UiScreen::kSound) {
    help = keys({{"tab 1-6", "section"},
                 {"←→", "band"},
                 {"↑↓", "gain"},
                 {", .", "frequency"},
                 {"w n", "width"},
                 {"t", "type"},
                 {"a d", "add delete"},
                 {"p", "preset"},
                 {"space", "A/B"},
                 {"c v", "copy paste"},
                 {"g", "group"},
                 {"h l x r", "crossover"},
                 {"j k", "speaker"},
                 {"s", "next scene"},
                 {"o", "more"},
                 {"q", "quit"}},
                p);
  } else if (m.screen() == UiScreen::kSpeakers) {
    help = keys({{"tab 1-6", "section"},
                 {"↑↓", "speaker"},
                 {"a r", "add remove"},
                 {"s", "find"},
                 {"p c d", "pair connect disconnect"},
                 {"t f", "trust forget"},
                 {"v", "codec"},
                 {"C", "codecs auto"},
                 {"S", "self-heal"},
                 {"A", "auto-join"},
                 {"g", "refresh"},
                 {"o", "more"},
                 {"q", "quit"}},
                p);
  } else if (m.screen() == UiScreen::kRoom) {
    help = keys({{"tab 1-6", "section"},
                 {"c", "measure timing"},
                 {"v", "verify"},
                 {"x", "stop"},
                 {"m", "measure room"},
                 {"a u", "apply undo"},
                 {"j k", "speaker"},
                 {"r", "refresh"},
                 {"o", "more"},
                 {":", "command"},
                 {"q", "quit"}},
                p);
  } else if (m.screen() == UiScreen::kSystem) {
    help = keys({{"tab 1-6", "section"},
                 {"d", "check"},
                 {"t g", "take over, give back"},
                 {"l", "latency"},
                 {"e", "resampler"},
                 {"s", "stop source"},
                 {"w", "next zone"},
                 {"r", "refresh"},
                 {"o", "more"},
                 {":", "command"},
                 {"q", "quit"}},
                p);
  } else if (m.screen() == UiScreen::kMixer) {
    help = keys({{"esc", "back"},
                 {"←→", "adjust"},
                 {"⇧←→", "×5"},
                 {"↑↓", "speaker"},
                 {"v b x", "volume balance matrix"},
                 {"r", "route"},
                 {"i", "polarity"},
                 {"m s", "mute solo"},
                 {"0", "reset"},
                 {"q", "quit"}},
                p);
  } else {
    help = keys({{"tab 1-6", "section"},
                 {"↑↓", "speaker"},
                 {"←→", "volume"},
                 {"[ ]", "all"},
                 {"m", "mute"},
                 {"r", "measure"},
                 {"x", "remove"},
                 {"enter", "details"},
                 {m.shortcut("night", "n"), "night"},
                 {m.shortcut("loudness", "u"), "loudness"},
                 {m.shortcut("sleep", "z"), "sleep"},
                 {m.shortcut("dialogue", "D"), "dialogue"},
                 {m.shortcut("mono", "M"), "mono"},
                 {"o", "more"},
                 {":", "command"},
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
  Element body = m.screen() == UiScreen::kMixer      ? view::details_screen(m, p, hits)
                 : m.screen() == UiScreen::kTune     ? view::tune_screen(m, p, hits)
                 : m.screen() == UiScreen::kSound    ? view::sound_screen(m, p, hits)
                 : m.screen() == UiScreen::kSpeakers ? view::devices_screen(m, p, hits)
                 : m.screen() == UiScreen::kRoom     ? view::room_screen(m, p, hits)
                 : m.screen() == UiScreen::kSystem   ? view::system_screen(m, p)
                                                     : view::now_screen(m, p, hits);
  if (m.outputs().empty() && m.screen() != UiScreen::kSpeakers && m.screen() != UiScreen::kSystem &&
      m.screen() != UiScreen::kRoom && m.screen() != UiScreen::kNow) {
    body = vbox({text(""), text("  no speakers in this zone: add some on Speakers (2)") | color(p.warn)});
  }
  // The screen gives way first: the command line and the keys stay when the terminal is short.
  return vbox(
      {view::top_bar(m, p, hits), separator() | color(p.faint), std::move(body) | yflex_shrink | flex,
       view::command_area(m, p),
       view::form_area(
           m.form(), std::string(to_string(m.screen() == UiScreen::kMixer ? UiScreen::kNow : m.screen())), p),
       view::footer(m, p)});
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
