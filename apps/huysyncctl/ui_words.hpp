// What the terminal interface calls things: the web UI's words, never the plumbing (no ids, no "cached",
// no backend names). Pure. Thread-safety: none needed.
#pragma once

#include <string>
#include <string_view>

namespace huysync::ctl {

// "Bluetooth", "HDMI", "USB", "Wired", "Phone", "Simulated", from an output's id and name.
std::string kind_word(std::string_view id, std::string_view name);
// A device type as the daemon lists it ("bluetooth", "analog", "hdmi", "usb", "virtual") in words.
std::string type_word(std::string_view type);
// A Bluetooth signal strength (dBm) as four bars: "▂▄▆█" full, fainter bars as spaces.
std::string signal_bars(int rssi_dbm);
// A kind of source (source.list's "kind") as the web names it: "Test tone", "Line-in", "A file"…
std::string source_kind_word(std::string_view kind);
// An output's state as people say it: "in step", "joining", "catching up", "lost", "opening".
std::string state_word(std::string_view state);
// Where an output's delay comes from: "measured", "saved", "from the speaker",
// "typical for the model", "estimated".
std::string delay_source_word(std::string_view source);

}  // namespace huysync::ctl
