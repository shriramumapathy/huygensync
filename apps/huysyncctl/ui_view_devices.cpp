// 'huysyncctl ui', Devices: the outputs the daemon can play on and the Bluetooth devices it knows, with
// what each can be asked to do.
#include "ui_view_parts.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

Element battery_cell(const std::optional<int>& b, const Palette& p) {
  if (!b) return cell(text(""), 7);
  const Color c = *b <= 15 ? p.bad : *b <= 35 ? p.warn : p.good;
  return cell(text("▮ " + std::to_string(*b) + "%") | color(c), 7);
}

// "sbc" now, and "+2" when two more can be chosen with v.
Element codec_cell(const DeviceRow& r, const Palette& p) {
  if (r.codec.empty()) return cell(text(""), 12);
  std::string more = r.codecs.size() > 1 ? " +" + std::to_string(r.codecs.size() - 1) : "";
  return cell(hbox({text(r.codec), label(more, p)}), 12);
}

Element output_row(const DeviceRow& r, bool selected, const Palette& p) {
  const char* where = r.in_group ? "in group" : r.known ? "known" : "";
  const Color wc = r.in_group ? p.good : p.accent;
  Element name = text(shown_name(r.name, r.id, 26));
  if (selected) name = std::move(name) | bold;
  return hbox({marker(selected, p), cell(std::move(name), 28), cell(label(clip(clean(r.id), 30), p), 32),
               cell(label(clip(clean(r.type), 10), p), 11), cell(text(where) | color(wc), 10),
               battery_cell(r.battery, p), codec_cell(r, p)});
}

Element bluetooth_row(const DeviceRow& r, bool selected, const Palette& p) {
  Element name = text(shown_name(r.name, r.id, 26));
  if (selected) name = std::move(name) | bold;
  const auto on = [&](bool v, const char* word) { return cell(v ? text(word) : label("·", p), 10); };
  Elements row{marker(selected, p),
               cell(std::move(name), 28),
               cell(label(r.id, p), 19),
               on(r.paired, "paired"),
               on(r.trusted, "trusted"),
               on(r.connected, "connected") | color(r.connected ? p.good : Color(Color::Default)),
               battery_cell(r.battery, p),
               cell(label(r.rssi ? std::to_string(*r.rssi) + " dBm" : "", p), 9),
               codec_cell(r, p)};
  if (!r.audio_sink) row.push_back(label("not a speaker", p));
  return hbox(std::move(row));
}

}  // namespace

Element devices_screen(const UiModel& m, const Palette& p, UiHits& hits) {
  const DevicesModel& d = m.devices();
  hits.devices.assign(d.rows().size(), Box{1, 0, 1, 0});
  if (!d.loaded()) return vbox({text(""), label("  asking the daemon for its devices…", p)});
  Elements outputs;
  Elements bluetooth;
  for (std::size_t i = 0; i < d.rows().size(); ++i) {
    const DeviceRow& r = d.rows()[i];
    const bool selected = i == d.selected();
    if (r.kind == DeviceRow::Kind::kOutput) {
      outputs.push_back(output_row(r, selected, p) | reflect(hits.devices[i]));
    } else {
      bluetooth.push_back(bluetooth_row(r, selected, p) | reflect(hits.devices[i]));
    }
  }
  if (outputs.empty()) outputs.push_back(label("  none: connect a speaker, or plug one in", p));
  if (bluetooth.empty()) bluetooth.push_back(label("  none known: press s to look for some", p));
  const Element join =
      hbox({label(" auto-join ", p), d.auto_join() ? text("on") | color(p.good) : text("off") | color(p.warn),
            label(d.auto_join() ? "  outputs the group had join again when they appear"
                                : "  outputs that appear are only announced",
                  p)});
  Element codecs =
      hbox({label(" codecs ", p), d.codecs_auto() ? text("auto") | color(p.good) : text("fixed"),
            label(d.codecs_auto() ? "  chosen so the group fits the radio" : "  as you set them (v)", p)});
  if (d.codecs_auto() && d.selected() < d.rows().size() && !d.rows()[d.selected()].codec_reason.empty())
    codecs = hbox({std::move(codecs), label("; this one: " + d.rows()[d.selected()].codec_reason, p)});
  const Element heal =
      hbox({label(" self-heal ", p), d.self_heal() ? text("on") | color(p.good) : text("off"),
            label(d.self_heal() ? "  timing checked quietly while music plays (S)"
                                : "  the microphone stays off (S)",
                  p)});
  const Element scan =
      d.scanning() ? text(" ● looking for devices") | color(p.accent) : label(" not looking", p);
  return vbox({text(""), panel("Outputs", vbox(std::move(outputs)), p), join, codecs, heal, text(""),
               panel("Bluetooth", vbox(std::move(bluetooth)), p), scan});
}

}  // namespace huysync::ctl::view
