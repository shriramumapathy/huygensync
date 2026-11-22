// huysync-tray, the part with no D-Bus in it: what the desktop's media controls (MPRIS2) and the tray menu
// show, from the daemon's telemetry, and which API request each click or media key sends. Pure and
// unit-tested; tray_bus.cpp puts it on the session bus.
//   Play/Pause  the group is muted and unmuted (its volume is kept): "pause" for system audio, which has
//               nothing to stop.
//   Next/Prev   the next or previous saved scene.
//   Volume      the group volume (MPRIS's 0..1 is the gain, capped at 1 there).
// Thread-safety: none; the tray's one thread owns it. Not real-time safe.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/api/protocol.hpp"

namespace huysync::tray {

struct Request {
  std::string method;
  api::Json params;
};

struct MenuItem {
  int id = 0;
  std::string label;  // empty: a separator
  bool toggle = false;
  bool on = false;
  bool enabled = true;
};

// What a menu entry does beyond a request.
enum class Local : std::uint8_t { kNone, kOpen, kQuit };

class TrayModel {
 public:
  static constexpr int kOpen = 1;
  static constexpr int kMute = 3;
  static constexpr int kNight = 4;
  static constexpr int kDialogue = 5;
  static constexpr int kNextScene = 6;
  static constexpr int kSleep = 7;
  static constexpr int kQuit = 9;
  static constexpr int kSleepSteps[] = {15, 30, 60, 90};

  // A telemetry frame. True when something shown changed (the bus layer then tells the desktop).
  bool update(const api::Json& telemetry);
  void set_connected(bool on);
  // A scene.list result: the names in order, for Next and Previous.
  void set_scenes(std::vector<std::string> names) { scenes_ = std::move(names); }

  // MPRIS
  [[nodiscard]] std::string playback_status() const;  // Playing | Paused | Stopped
  [[nodiscard]] double volume() const;                // 0..1
  [[nodiscard]] std::string title() const;
  [[nodiscard]] bool connected() const { return connected_; }
  // The daemon's sync verdict ("in_sync", "acceptable", "out_of_sync"), empty while idle.
  [[nodiscard]] const std::string& sync() const { return sync_; }
  [[nodiscard]] std::optional<Request> play_pause() const;
  [[nodiscard]] std::optional<Request> play() const;
  [[nodiscard]] std::optional<Request> pause() const;
  [[nodiscard]] std::optional<Request> next_scene(int step) const;
  [[nodiscard]] std::optional<Request> set_volume(double v) const;
  [[nodiscard]] std::optional<Request> scroll(int delta) const;  // the tray icon's wheel: a decibel a notch

  // Tray menu
  [[nodiscard]] std::vector<MenuItem> menu() const;
  [[nodiscard]] std::string tooltip() const;
  // The request a menu entry sends, and what it does here.
  [[nodiscard]] std::pair<std::optional<Request>, Local> activate(int id) const;

 private:
  [[nodiscard]] int next_sleep_step() const;
  bool connected_ = false;
  bool source_active_ = false;
  double gain_ = 1.0;
  double unmuted_gain_ = 1.0;  // what Play goes back to
  bool night_ = false;
  bool dialogue_ = false;
  double sleep_s_ = 0.0;
  std::string scene_;
  std::string source_;
  std::string sync_;
  std::vector<std::string> scenes_;
};

}  // namespace huysync::tray
