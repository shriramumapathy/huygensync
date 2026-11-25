#include "tray_model.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "huysync/api/source_words.hpp"

namespace huysync::tray {
namespace {

using api::Json;

constexpr double kMaxGain = 4.0;  // what the API takes (+12 dB)

double num(const Json& j, const char* key, double fallback) {
  const auto it = j.find(key);
  return it != j.end() && it->is_number() ? it->get<double>() : fallback;
}

std::string text(const Json& j, const char* key) {
  const auto it = j.find(key);
  if (it == j.end() || !it->is_string()) return {};
  std::string s;
  for (const char c : it->get<std::string>()) {
    if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7f && s.size() < 80) s += c;  // shown by the desktop
  }
  return s;
}

}  // namespace

bool TrayModel::update(const Json& t) {
  const Json engine = t.value("engine", Json::object());
  const Json group = t.value("group", Json::object());
  const auto before = std::tuple(source_active_, gain_, night_, dialogue_, std::ceil(sleep_s_ / 60.0), scene_,
                                 source_, sync_);
  source_active_ = engine.value("source_active", false);
  source_ = text(engine, "source");
  gain_ = std::clamp(num(engine, "volume", gain_), 0.0, kMaxGain);
  if (gain_ > 0.0) unmuted_gain_ = gain_;
  night_ = group.value("night", false);
  dialogue_ = group.value("voice", Json::object()).value("dialogue", false);
  sleep_s_ = num(group, "sleep_remaining_s", 0.0);
  scene_ = text(group.value("scene", Json::object()), "current");
  sync_ = text(group.value("sync", Json::object()), "verdict");
  return before != std::tuple(source_active_, gain_, night_, dialogue_, std::ceil(sleep_s_ / 60.0), scene_,
                              source_, sync_);
}

void TrayModel::set_connected(bool on) { connected_ = on; }

// As the terminal UI's z: the step after the one that covers what is left; from the last one, off.
int TrayModel::next_sleep_step() const {
  if (sleep_s_ <= 0.0) return kSleepSteps[0];
  for (std::size_t i = 0; i < std::size(kSleepSteps); ++i) {
    if (kSleepSteps[i] >= sleep_s_ / 60.0 - 0.01)
      return i + 1 < std::size(kSleepSteps) ? kSleepSteps[i + 1] : 0;
  }
  return 0;
}

std::string TrayModel::playback_status() const {
  if (!connected_ || !source_active_) return "Stopped";
  return gain_ <= 0.0 ? "Paused" : "Playing";
}

double TrayModel::volume() const { return std::min(1.0, gain_); }

std::string TrayModel::title() const {
  if (!scene_.empty()) return scene_;
  if (!source_.empty()) return api::source_words(source_);
  return "HuygenSync";
}

std::optional<Request> TrayModel::play() const {
  if (!connected_) return std::nullopt;
  return Request{"group.set_volume", Json{{"gain", unmuted_gain_ > 0.0 ? unmuted_gain_ : 1.0}}};
}

std::optional<Request> TrayModel::pause() const {
  if (!connected_) return std::nullopt;
  return Request{"group.set_volume", Json{{"gain", 0.0}}};
}

std::optional<Request> TrayModel::play_pause() const { return gain_ <= 0.0 ? play() : pause(); }

std::optional<Request> TrayModel::next_scene(int step) const {
  if (!connected_ || scenes_.empty()) return std::nullopt;
  const auto it = std::find(scenes_.begin(), scenes_.end(), scene_);
  const auto n = static_cast<long>(scenes_.size());
  const long at = it == scenes_.end() ? (step > 0 ? -1 : 0) : std::distance(scenes_.begin(), it);
  const long next = ((at + step) % n + n) % n;
  return Request{"scene.apply", Json{{"name", scenes_[static_cast<std::size_t>(next)]}}};
}

std::optional<Request> TrayModel::set_volume(double v) const {
  if (!connected_ || !std::isfinite(v)) return std::nullopt;
  return Request{"group.set_volume", Json{{"gain", std::clamp(v, 0.0, 1.0)}}};
}

std::optional<Request> TrayModel::scroll(int delta) const {
  if (!connected_ || delta == 0) return std::nullopt;
  const double db = delta > 0 ? 1.0 : -1.0;
  const double from = gain_ > 0.0 ? gain_ : 0.01;
  return Request{"group.set_volume",
                 Json{{"gain", std::clamp(from * std::pow(10.0, db / 20.0), 0.0, kMaxGain)}}};
}

std::vector<MenuItem> TrayModel::menu() const {
  const bool c = connected_;
  const int next_sleep = next_sleep_step();
  const std::string sleep =
      sleep_s_ > 0.0 ? "Sleep: " + std::to_string(static_cast<int>(std::ceil(sleep_s_ / 60.0))) +
                           " min left, " + (next_sleep ? std::to_string(next_sleep) + " min" : "off")
                     : "Sleep in " + std::to_string(next_sleep) + " min";
  return {
      {kOpen, "Open HuygenSync", false, false, c},
      {2, "", false, false, true},
      {kMute, "Mute", true, gain_ <= 0.0, c},
      {kNight, "Night mode", true, night_, c},
      {kDialogue, "Clearer dialogue", true, dialogue_, c},
      {kNextScene,
       scenes_.empty() ? "Next scene" : "Next scene (now: " + (scene_.empty() ? "none" : scene_) + ")", false,
       false, c && !scenes_.empty()},
      {kSleep, sleep, false, false, c},
      {8, "", false, false, true},
      {kQuit, "Quit the tray icon", false, false, true},
  };
}

std::string TrayModel::tooltip() const {
  if (!connected_) return "HuygenSync: not running";
  std::string s = "HuygenSync: " + (sync_.empty() ? std::string("idle") : sync_);
  if (gain_ <= 0.0) s += ", muted";
  if (!scene_.empty()) s += ", " + scene_;
  return s;
}

std::pair<std::optional<Request>, Local> TrayModel::activate(int id) const {
  switch (id) {
    case kOpen:
      return {std::nullopt, Local::kOpen};
    case kQuit:
      return {std::nullopt, Local::kQuit};
    case kMute:
      return {play_pause(), Local::kNone};
    case kNight:
      return {connected_ ? std::optional(Request{"group.night_mode", Json{{"on", !night_}}}) : std::nullopt,
              Local::kNone};
    case kDialogue:
      return {connected_ ? std::optional(Request{"group.set_voice", Json{{"dialogue", !dialogue_}}})
                         : std::nullopt,
              Local::kNone};
    case kNextScene:
      return {next_scene(1), Local::kNone};
    case kSleep: {
      if (!connected_) return {std::nullopt, Local::kNone};
      return {Request{"group.sleep", Json{{"minutes", next_sleep_step()}}}, Local::kNone};
    }
    default:
      return {std::nullopt, Local::kNone};
  }
}

}  // namespace huysync::tray
