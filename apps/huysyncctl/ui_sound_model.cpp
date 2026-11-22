#include "ui_sound_model.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "ui_model.hpp"

namespace huysync::ctl {

using api::Json;

void SoundModel::update(const Json& t) {
  const Json group = json_object(t, "group");
  const Json engine = json_object(t, "engine");
  const Json scene = json_object(group, "scene");
  scene_ = json_text(scene, "current");
  crossfading_ = scene.value("crossfading", false);
  night_ = group.value("night", false);
  loudness_ = json_object(engine, "loudness").value("enabled", false);
  loudness_gain_db_ = json_number(engine, "loudness_gain_db");
  sleep_remaining_s_ = json_number(group, "sleep_remaining_s");
  const Json voice = json_object(group, "voice");
  dialogue_ = voice.value("dialogue", false);
  mono_ = voice.value("mono", false);
}

bool SoundModel::on_key(std::string_view t) {
  if (t.size() == 1 && t[0] >= '1' && t[0] <= '9') {
    pending_scene_ = t[0] - '1';
    immediate_.push_back({"scene.list", Json::object()});
  } else if (t == "n") {
    immediate_.push_back({"group.night_mode", Json{{"on", !night_}}});
    night_ = !night_;
  } else if (t == "D") {
    immediate_.push_back({"group.set_voice", Json{{"dialogue", !dialogue_}}});
    dialogue_ = !dialogue_;
    message_ = dialogue_ ? "clearer dialogue on" : "clearer dialogue off";
  } else if (t == "M") {
    immediate_.push_back({"group.set_voice", Json{{"mono", !mono_}}});
    mono_ = !mono_;
    message_ = mono_ ? "mono on: both sides play the same" : "mono off";
  } else if (t == "u") {
    immediate_.push_back({"source.set_loudness", Json{{"enabled", !loudness_}}});
    loudness_ = !loudness_;
  } else if (t == "z") {
    // The timer is "on" the smallest step that covers what is left; a press goes to the step after it,
    // and from the last one to off. Off goes to the first.
    int next = kSleepSteps[0];
    if (sleep_remaining_s_ > 0.0) {
      next = 0;
      const double left_min = sleep_remaining_s_ / 60.0;
      const auto n = std::size(kSleepSteps);
      for (std::size_t i = 0; i < n; ++i) {
        if (kSleepSteps[i] >= left_min - 0.01) {
          next = i + 1 < n ? kSleepSteps[i + 1] : 0;
          break;
        }
      }
    }
    immediate_.push_back({"group.sleep", Json{{"minutes", next}}});
    sleep_remaining_s_ = next * 60.0;
    message_ = next == 0 ? "sleep timer off" : "sleep in " + std::to_string(next) + " min";
  } else {
    return false;
  }
  return true;
}

std::vector<TuneRequest> SoundModel::take_requests() {
  std::vector<TuneRequest> out = std::move(immediate_);
  immediate_.clear();
  return out;
}

void SoundModel::next_scene() {
  pending_scene_ = kNextScene;
  immediate_.push_back({"scene.list", Json::object()});
}

void SoundModel::on_reply(const TuneRequest& request, const std::string& error) {
  if (error.empty()) return;
  if (request.method == "scene.list") {
    pending_scene_ = -1;
    message_ = error;
    return;
  }
  if (request.method == "group.night_mode") night_ = !night_;
  if (request.method == "source.set_loudness") loudness_ = !loudness_;
  if (request.method == "scene.apply" || request.method == "group.night_mode" ||
      request.method == "source.set_loudness" || request.method == "group.sleep")
    message_ = error;
}

void SoundModel::on_result(const TuneRequest& request, const Json& result) {
  if (request.method != "scene.list" || !result.is_object()) return;
  scenes_.clear();
  for (const auto& s : result.value("scenes", Json::array())) {
    if (const std::string n = json_text(s, "name"); !n.empty()) scenes_.push_back(n);
  }
  if (pending_scene_ == kNextScene) {
    const auto at = std::find(scenes_.begin(), scenes_.end(), scene_);
    const auto index = static_cast<std::size_t>(at - scenes_.begin());
    pending_scene_ = at == scenes_.end() ? 0 : static_cast<int>((index + 1) % scenes_.size());
  }
  if (pending_scene_ < 0) return;
  const auto i = static_cast<std::size_t>(pending_scene_);
  pending_scene_ = -1;
  if (i >= scenes_.size()) {
    message_ = scenes_.empty() ? "no scenes saved: huysyncctl scene save NAME"
                               : "only " + std::to_string(scenes_.size()) + " scenes saved";
    return;
  }
  immediate_.push_back({"scene.apply", Json{{"name", scenes_[i]}}});
  message_ = "crossfading to " + scenes_[i] + "…";
}

}  // namespace huysync::ctl
