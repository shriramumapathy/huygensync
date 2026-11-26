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
