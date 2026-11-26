// 'huysyncctl ui', Speakers: what plays in this zone, what could, and the Bluetooth speakers nearby, as on
// the web's Speakers page: names and kinds in words, never ids or addresses; the switches for how speakers
// join under them.
#include <algorithm>
#include <cctype>

#include "ui_view_parts.hpp"
#include "ui_words.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

std::string upper(std::string s) {
  for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

Element battery_cell(const std::optional<int>& b, const Palette& p) {
  if (!b) return cell(text(""), 6);
  const Color c = *b <= 15 ? p.bad : *b <= 35 ? p.warn : p.dim;
  return cell(text(std::to_string(*b) + "%") | color(c), 6);
}

// "SBC", and "+2" when two more can be chosen with v.
Element codec_cell(const DeviceRow& r, const Palette& p) {
  if (r.codec.empty()) return cell(text(""), 10);
  std::string more = r.codecs.size() > 1 ? " +" + std::to_string(r.codecs.size() - 1) : "";
  return cell(hbox({text(upper(r.codec)) | color(p.value), label(more, p)}), 10);
}

Element name_cell(const DeviceRow& r, bool selected, const Palette& p) {
  Element name = text(shown_name(r.name, std::string(), 30)) | color(p.value);
  if (selected) name = std::move(name) | bold;
  return std::move(name) | flex;
}

Element output_row(const DeviceRow& r, bool selected, const Palette& p) {
  const std::string where = r.in_group ? "playing here" : r.known ? "joins by itself" : "available";
  return hbox({marker(selected, p), text(r.in_group ? "● " : "○ ") | color(r.in_group ? p.good : p.dim),
               name_cell(r, selected, p), cell(label(type_word(r.type), p), 11), cell(label(where, p), 16),
               battery_cell(r.battery, p), codec_cell(r, p)});
}

Element bluetooth_row(const DeviceRow& r, bool selected, const Palette& p) {
  const std::string state = !r.audio_sink ? "not a speaker"
                            : r.connected ? "connected"
                            : r.paired    ? (r.trusted ? "paired, trusted" : "paired")
                                          : "not paired";
  return hbox({marker(selected, p), text(r.connected ? "● " : "○ ") | color(r.connected ? p.good : p.dim),
               name_cell(r, selected, p), cell(label(state, p), 16),
               cell(text(r.rssi ? signal_bars(*r.rssi) : std::string()) | color(p.accent), 6),
               battery_cell(r.battery, p), codec_cell(r, p)});
}

Element switch_row(const std::string& key, const std::string& name, bool on, const std::string& about,
                   const Palette& p) {
  return hbox({text(key) | bold | color(p.accent) | size(WIDTH, EQUAL, 3),
               text(name) | color(p.value) | size(WIDTH, EQUAL, 12),
               text(on ? " on  " : " off ") | bold | color(on ? p.good : p.dim), label("  " + about, p)});
}

}  // namespace

Element devices_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  const DevicesModel& d = m.devices();
  hits.devices.assign(d.rows().size(), Box{1, 0, 1, 0});
  if (!d.loaded()) return vbox({text(""), label(" Asking the daemon for its speakers…", p)});
  Elements here;
  Elements available;
  Elements nearby;
  for (std::size_t i = 0; i < d.rows().size(); ++i) {
    const DeviceRow& r = d.rows()[i];
    const bool selected = i == d.selected();
    if (r.kind == DeviceRow::Kind::kOutput) {
      (r.in_group ? here : available).push_back(output_row(r, selected, p) | reflect(hits.devices[i]));
    } else {
      nearby.push_back(bluetooth_row(r, selected, p) | reflect(hits.devices[i]));
    }
  }
  if (here.empty()) here.push_back(label("None yet: choose one below and press a.", p));
  if (available.empty())
    available.push_back(label("Nothing else to play on: connect a speaker or plug one in.", p));
  if (nearby.empty()) nearby.push_back(label("None known: press s to look for some.", p));
  const std::string zone = m.zone() == "main" ? std::string("this zone") : clean(m.zone());
  Element look = d.scanning() ? text("· looking…") | color(p.accent) : label("· s looks", p);
  std::string codec_about =
      d.codecs_auto() ? "chosen so the group fits the radio" : "as you set them, with v";
  if (d.codecs_auto() && d.selected() < d.rows().size() && !d.rows()[d.selected()].codec_reason.empty())
    codec_about += ": " + d.rows()[d.selected()].codec_reason;
  return vbox({
      panel("In " + zone, vbox(std::move(here)), p),
      panel("Available", vbox(std::move(available)), p),
      window(hbox({text(" Bluetooth nearby ") | bold | color(p.value), look, text(" ")}),
             hbox({text(" "), vbox(std::move(nearby)) | color(p.value) | flex, text(" ")})) |
          color(p.faint),
      panel("How speakers join",
            vbox({switch_row("A", "auto-join", d.auto_join(),
                             d.auto_join() ? "speakers the zone had join again when they appear"
                                           : "speakers that appear are only announced",
                             p),
                  switch_row("C", "auto codec", d.codecs_auto(), codec_about, p),
                  switch_row(
                      "S", "self-heal", d.self_heal(),
                      d.self_heal() ? "timing checked quietly while music plays" : "the microphone stays off",
                      p)}),
            p),
  });
}

}  // namespace huysync::ctl::view
