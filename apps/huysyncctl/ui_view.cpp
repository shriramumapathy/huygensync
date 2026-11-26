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
  // One column of space inside the frame, so text never touches it.
  return window(text(" " + title + " ") | bold | color(p.value),
                hbox({text(" "), std::move(content) | color(p.value) | flex, text(" ")})) |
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

// How far apart the speakers are, in words and in the colour of the verdict; the microphone while it listens.
Element sync_figure(const UiModel& m, const Palette& p, bool wide) {
  std::vector<double> errors;
  for (const auto& o : m.outputs()) errors.push_back(o.error_ms);
  const double spread = spread_of(errors);
  const api::Json heal = json_object(m.group(), "self_heal");
  const Element mic = heal.contains("listening") && heal["listening"].is_string()
                          ? text("  ◉ listening") | color(p.accent)
                          : text("");
  if (errors.empty()) return hbox({label("no speakers", p), mic});
  const Color c = spread <= 1.0 ? p.good : spread <= 3.0 ? p.warn : p.bad;
  const char* verdict = spread <= 1.0 ? "● in sync " : spread <= 3.0 ? "● close " : "● out of step ";
  return hbox({text(wide ? verdict : "● ") | bold | color(c),
               label(fixed(spread, 2) + " ms" + (wide ? " apart" : ""), p), mic});
}

// The header: the mark and the name, the seven tabs (the current one filled with the accent), the verdict.
// Under it, the zone: its name, how many speakers, what plays, the scene, and the zone's volume.
Element top_bar(const UiModel& m, const Palette& p, UiHits& hits) {
  const bool wide = hits.width >= 120;
  Elements row{text(" ┃╲╱┃ ") | bold | color(p.accent)};
  if (wide) {
    row.push_back(text("HuygenSync") | bold | color(p.value));
    row.push_back(text("   "));
  }
  const UiScreen at = m.screen() == UiScreen::kMixer ? UiScreen::kHome : m.screen();
  for (std::size_t i = 0; i < kUiTabs; ++i) {
    const auto screen = static_cast<UiScreen>(i);
    Element tab = text(" " + std::string(to_string(screen)) + " ");
    tab = screen == at ? std::move(tab) | bold | bgcolor(p.accent) | color(p.base)
                       : std::move(tab) | color(p.dim);
    row.push_back(std::move(tab) | reflect(hits.tabs[i]));
    row.push_back(text(" "));
  }
  row.push_back(filler());
  row.push_back(sync_figure(m, p, wide));
  row.push_back(text(" "));

  const std::size_t n = m.outputs().size();
  Elements about{text(" "), text(m.zone() == "main" ? std::string("Main zone") : clean(m.zone())) | bold |
                                color(p.value)};
  const auto part = [&](std::string s) {
    about.push_back(label("  ·  ", p));
    about.push_back(text(std::move(s)) | color(p.value));
  };
  part(n == 0 ? std::string("no speakers") : std::to_string(n) + (n == 1 ? " speaker" : " speakers"));
  if (const std::string src = json_text(m.engine(), "source"); !src.empty())
    part(clean(api::source_words(src)));
  if (!m.sound().scene().empty()) part(clean(m.sound().scene()) + " scene");
  if (m.screen() == UiScreen::kMixer && m.selected() < n) {
    const UiOutput& o = m.outputs()[m.selected()];
    part("details of " + shown_name(o.name, o.id, 30));
  }
  about.push_back(filler());
  about.push_back(label("volume ", p));
  about.push_back(slider(volume_fraction(m.master_gain()), 12, p.accent, p) | reflect(hits.master));
  about.push_back(right(volume_text(m.master_gain()), 9));
  about.push_back(text(" "));
  return vbox({text(""), hbox(std::move(row)), separator() | color(p.faint), hbox(std::move(about))});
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

// Every key of the screen in front, most used first. The footer shows the first few; '?' shows them all.
std::vector<std::pair<std::string, std::string>> screen_keys(const UiModel& m) {
  if (m.command().active())
    return {{"Enter", "run"},
            {"Tab", "complete"},
            {"↑↓", "earlier"},
            {"Esc", "close"},
            {"help", "every command"}};
  switch (m.screen()) {
    case UiScreen::kTune:
      return {{"j k", "speaker"}, {"h l", "lag"},  {"c", "clicks"}, {"m", "mute"}, {"s", "solo"},
              {"H L", "lag ×5"},  {", .", "step"}, {"0", "zero"},   {"u", "undo"}};
    case UiScreen::kSound:
      return {{"←→", "band"},           {"↑↓", "gain"},         {"j k", "speaker"}, {"p", "preset"},
              {"space", "compare A/B"}, {", .", "frequency"},   {"w n", "width"},   {"t", "type"},
              {"a d", "add, delete"},   {"c v", "copy, paste"}, {"g", "group"},     {"h l x r", "crossover"},
              {"s", "next scene"}};
    case UiScreen::kSpeakers:
      return {{"↑↓", "speaker"},
              {"a r", "add, remove"},
              {"s", "find"},
              {"p c d", "pair, connect, disconnect"},
              {"t f", "trust, forget"},
              {"v", "codec"},
              {"C", "codecs auto"},
              {"S", "self-heal"},
              {"A", "auto-join"},
              {"g", "look again"}};
    case UiScreen::kWatch:
      return {{"w", "open a video"}, {"space", "play, pause"}, {"←→", "10 s back, on"},
              {"n", "picture on"},   {", .", "picture delay"}, {"x", "stop"}};
    case UiScreen::kRoom:
      return {{"c", "measure timing"}, {"m", "measure the room"}, {"a u", "apply, undo"}, {"v", "verify"},
              {"x", "stop"},           {"j k", "speaker"},        {"r", "read again"}};
    case UiScreen::kSettings:
      return {{"l", "latency"},   {"e", "resampler"},       {"t g", "take over, give back"},
              {"d", "check"},     {"s", "stop what plays"}, {"w", "next zone"},
              {"r", "read again"}};
    case UiScreen::kMixer:
      return {{"Esc", "back"}, {"←→", "adjust"}, {"↑↓", "speaker"}, {"v b x", "volume, balance, matrix"},
              {"⇧←→", "×5"},   {"r", "route"},   {"i", "polarity"}, {"m s", "mute, solo"},
              {"0", "reset"}};
    case UiScreen::kHome:
      break;
  }
  return {{"↑↓", "speaker"},
          {"←→", "volume"},
          {"m", "mute"},
          {"Enter", "details"},
          {"r", "measure"},
          {"x", "remove"},
          {m.shortcut("night", "n"), "night"},
          {m.shortcut("loudness", "u"), "loudness"},
          {m.shortcut("sleep", "z"), "sleep"},
          {m.shortcut("dialogue", "D"), "dialogue"},
          {m.shortcut("mono", "M"), "mono"}};
}

// The keys every screen has.
const std::vector<std::pair<std::string, std::string>>& global_keys() {
  static const std::vector<std::pair<std::string, std::string>> k{
      {"1–7  Tab", "screens"}, {"[ ]  { }", "volume, all speakers"},
      {"o", "more actions"},   {":", "type a command"},
      {"?", "these keys"},     {"q", "quit"}};
  return k;
}

Element key_hint(const std::string& key, const std::string& what, const Palette& p) {
  return hbox({text(" " + key) | bold | color(p.accent), label(" " + what + " ", p)});
}

// One line: the screen's first keys, then '?' and q at the right. A message, when there is one, above it.
Element footer(const UiModel& m, const Palette& p, int width) {
  const auto all = screen_keys(m);
  Elements line;
  const std::size_t kShown = width >= 140 ? 6 : width >= 110 ? 5 : width >= 90 ? 4 : 3;
  for (std::size_t i = 0; i < all.size() && i < kShown; ++i)
    line.push_back(key_hint(all[i].first, all[i].second, p));
  line.push_back(filler());
  line.push_back(key_hint("?", "all keys", p));
  line.push_back(key_hint("q", "quit", p));
  Elements out;
  if (!m.message().empty()) out.push_back(text(" " + clean(m.message())) | color(p.warn));
  out.push_back(separator() | color(p.faint));
  out.push_back(hbox(std::move(line)));
  return vbox(std::move(out));
}

// '?': every key of the screen, then the keys of every screen, over the middle of it.
Element keys_overlay(const UiModel& m, const Palette& p) {
  const auto column = [&](const std::vector<std::pair<std::string, std::string>>& keys) {
    Elements rows;
    for (const auto& [k, what] : keys)
      rows.push_back(
          hbox({text(k) | bold | color(p.accent) | size(WIDTH, EQUAL, 12), text(what) | color(p.value)}));
    return vbox(std::move(rows));
  };
  const std::string here = std::string(to_string(m.screen()));
  Element content =
      hbox({vbox({text(here) | bold | color(p.value), text(""), column(screen_keys(m))}), text("     "),
            vbox({text("Everywhere") | bold | color(p.value), text(""), column(global_keys())})});
  return window(text(" Keys ") | bold | color(p.value),
                vbox({std::move(content), text(""), label("any key closes this", p)}) | color(p.value)) |
         color(p.faint) | clear_under | center;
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
                 : m.screen() == UiScreen::kWatch    ? view::watch_screen(m, p)
                 : m.screen() == UiScreen::kTune     ? view::tune_screen(m, p, hits)
                 : m.screen() == UiScreen::kSound    ? view::sound_screen(m, p, hits)
                 : m.screen() == UiScreen::kSpeakers ? view::devices_screen(m, p, hits)
                 : m.screen() == UiScreen::kRoom     ? view::room_screen(m, p, hits)
                 : m.screen() == UiScreen::kSettings ? view::system_screen(m, p)
                                                     : view::now_screen(m, p, hits);
  if (m.outputs().empty() &&
      (m.screen() == UiScreen::kSound || m.screen() == UiScreen::kTune || m.screen() == UiScreen::kMixer)) {
    body = vbox({text(""), hbox({text("  No speakers in this zone yet. ") | color(p.value),
                                 view::label("Add some on Speakers: press 2.", p)})});
  }
  // The screen gives way first: the command line and the keys stay when the terminal is short.
  Element page = vbox(
      {view::top_bar(m, p, hits), text(""),
       hbox({text(" "), std::move(body) | flex, text(" ")}) | yflex_shrink | flex, view::command_area(m, p),
       view::form_area(m.form(),
                       std::string(to_string(m.screen() == UiScreen::kMixer ? UiScreen::kHome : m.screen())),
                       p),
       view::footer(m, p, hits.width)});
  if (m.keys_open()) page = dbox({std::move(page), view::keys_overlay(m, p)});
  return page;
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
