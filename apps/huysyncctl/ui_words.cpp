#include "ui_words.hpp"

namespace huysync::ctl {
namespace {
bool has(std::string_view s, std::string_view part) { return s.find(part) != std::string_view::npos; }
}  // namespace

std::string kind_word(std::string_view id, std::string_view name) {
  if (id.starts_with("bluealsa:") || id.starts_with("bt:")) return "Bluetooth";
  if (id.starts_with("webaudio:")) return "Phone";
  if (id.starts_with("fake")) return "Simulated";
  if (has(name, "HDMI") || has(id, "HDMI")) return "HDMI";
  if (has(name, "USB") || has(id, "USB")) return "USB";
  return "Wired";
}

std::string type_word(std::string_view type) {
  if (type == "bluetooth") return "Bluetooth";
  if (type == "hdmi") return "HDMI";
  if (type == "usb") return "USB";
  if (type == "analog" || type == "jack" || type == "builtin") return "Wired";
  if (type == "virtual") return "Simulated";
  if (type == "phone" || type == "webaudio") return "Phone";
  return type.empty() ? std::string("Speaker") : std::string(type);
}

std::string signal_bars(int rssi) {
  const int bars = rssi >= -55 ? 4 : rssi >= -67 ? 3 : rssi >= -78 ? 2 : rssi >= -90 ? 1 : 0;
  static constexpr const char* kBar[] = {"▂", "▄", "▆", "█"};
  std::string out;
  for (int i = 0; i < 4; ++i) out += i < bars ? kBar[i] : " ";
  return out;
}

std::string source_kind_word(std::string_view kind) {
  if (kind == "loopback") return "This computer's sound";
  if (kind == "capture") return "Line-in";
  if (kind == "file") return "A file";
  if (kind == "network") return "Another computer";
  if (kind == "pipe") return "Another program";
  if (kind == "mix") return "Several at once";
  if (kind == "watch") return "A video";
  if (kind == "tone") return "Test tone";
  if (kind == "click") return "Clicks";
  if (kind == "silence") return "Silence";
  return std::string(kind);
}

std::string state_word(std::string_view state) {
  if (state == "locked") return "in step";
  if (state == "priming" || state == "starting" || state == "syncing") return "joining";
  if (state == "degraded") return "catching up";
  if (state == "lost") return "lost";
  if (state == "opening") return "opening";
  return state.empty() ? std::string("…") : std::string(state);
}

std::string delay_source_word(std::string_view source) {
  if (source == "measured" || source == "acoustic") return "measured";
  if (source == "cached") return "saved";
  if (source == "reported" || source == "delay_report") return "from the speaker";
  if (source == "database") return "typical for the model";
  return "estimated";
}

}  // namespace huysync::ctl
