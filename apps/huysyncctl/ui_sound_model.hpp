// 'huysyncctl ui', the sound controls on the Dashboard: scenes (1 to 9, the saved ones in name order;
// the list is asked for when a number is pressed), night mode (n), loudness
// normalisation (u), the sleep timer (z), clearer dialogue (D) and mono (M). Telemetry, keys and replies in,
// API requests out. Pure and unit-tested; ui_view_dashboard.cpp draws it. Thread-safety: none; one thread.
// Not real-time safe.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "tune.hpp"

namespace huysync::ctl {

class SoundModel {
 public:
  static constexpr int kSleepSteps[] = {15, 30, 60, 90};

  void update(const api::Json& telemetry);
  // True when the key was one of these controls.
  bool on_key(std::string_view token);
  std::vector<TuneRequest> take_requests();
  void on_reply(const TuneRequest& request, const std::string& error);
  void on_result(const TuneRequest& request, const api::Json& result);

  [[nodiscard]] const std::vector<std::string>& scenes() const { return scenes_; }
  [[nodiscard]] const std::string& scene() const { return scene_; }
  [[nodiscard]] bool crossfading() const { return crossfading_; }
  [[nodiscard]] bool night() const { return night_; }
  [[nodiscard]] bool loudness() const { return loudness_; }
  [[nodiscard]] bool dialogue() const { return dialogue_; }
  [[nodiscard]] bool mono() const { return mono_; }
  [[nodiscard]] double loudness_gain_db() const { return loudness_gain_db_; }
  [[nodiscard]] double sleep_remaining_s() const { return sleep_remaining_s_; }
  [[nodiscard]] const std::string& message() const { return message_; }

 private:
  std::vector<std::string> scenes_;
  std::string scene_;
  bool crossfading_ = false;
  bool night_ = false;
  bool loudness_ = false;
  bool dialogue_ = false;
  bool mono_ = false;
  double loudness_gain_db_ = 0.0;
  double sleep_remaining_s_ = 0.0;
  std::vector<TuneRequest> immediate_;
  int pending_scene_ = -1;  // pressed; applied when the fresh list arrives
  std::string message_;
};

}  // namespace huysync::ctl
