#include "ui_panels_model.hpp"

#include <algorithm>
#include <iterator>
#include <sstream>

#include "render.hpp"
#include "ui_model.hpp"

namespace huysync::ctl {

using api::Json;

namespace {

// The entry after `current` in `list`, from the first again after the last.
template <std::size_t N>
std::string next_of(const char* const (&list)[N], const std::string& current) {
  for (std::size_t i = 0; i < N; ++i) {
    if (current == list[i]) return list[(i + 1) % N];
  }
  return list[0];
}

}  // namespace

void PanelModel::set_visible(bool visible) {
  if (visible && !visible_) stale_ = true;  // fresh each time it comes to the front
  visible_ = visible;
}

void PanelModel::send(std::string method, Json params, std::string saying) {
  immediate_.push_back({std::move(method), std::move(params)});
  message_ = std::move(saying);
}

std::vector<TuneRequest> PanelModel::take_requests() {
  std::vector<TuneRequest> out = std::move(immediate_);
  immediate_.clear();
  if (visible_ && stale_) {
    for (const auto& m : reads_) out.push_back({m, Json::object()});
    stale_ = false;
  }
  return out;
}

void PanelModel::on_reply(const TuneRequest& request, const std::string& error) {
  if (error.empty()) return;
  if (std::find(reads_.begin(), reads_.end(), request.method) != reads_.end()) {
    text_[request.method] = on_refused_read(request.method, error).value_or("not available: " + error);
    return;
  }
  for (const auto& r : immediate_) {
    if (r.method == request.method) return;  // not ours to report twice
  }
  if (visible_) {
    message_ = error;
    stale_ = true;  // show what the daemon has, not what the key asked for
  }
}

void PanelModel::on_result(const TuneRequest& request, const Json& result) {
  if (std::find(reads_.begin(), reads_.end(), request.method) == reads_.end()) return;
  text_[request.method] = render(request.method, result);
  on_read(request.method, result);
}

std::vector<std::string> PanelModel::block(const std::string& method) const {
  std::vector<std::string> out;
  const auto it = text_.find(method);
  if (it == text_.end()) return out;
  std::istringstream in(it->second);
  for (std::string line; std::getline(in, line);) out.push_back(line);
  while (!out.empty() && out.back().empty()) out.pop_back();
  return out;
}

bool RoomModel::on_key(std::string_view t, const std::string& selected) {
  if (t == "c") {
    send("calibration.start", Json::object(), "calibrating the group: every output plays a short sweep");
  } else if (t == "v") {
    if (selected.empty()) {
      message_ = "no output to verify";
      return true;
    }
    send("calibration.verify", Json{{"id", selected}}, "verifying " + selected);
  } else if (t == "x") {
    if (job_ == 0) {
      message_ = "nothing is being measured";
      return true;
    }
    send("calibration.cancel", Json{{"job", job_}}, "stopping the measurement");
  } else if (t == "m") {
    send("room.measure", Json::object(), "measuring the room: a wide sweep from every output");
  } else if (t == "a") {
    send("room.apply", Json::object(), "room correction applied (u puts back what was there)");
  } else if (t == "u") {
    send("room.undo", Json::object(), "room correction undone");
  } else if (t == "r") {
    refresh();
  } else {
    return false;
  }
  return true;
}

void RoomModel::on_event(const Json& e) {
  const std::string type = json_text(e, "type");
  if (type == "job") {
    const std::string kind = json_text(e, "kind");
    if (kind != "calibration" && kind != "room") return;
    const std::string state = json_text(e, "state");
    const auto id = static_cast<std::int64_t>(json_number(e, "job"));
    if (state == "queued" || state == "running") {
      job_ = id;
      if (visible()) {
        const auto pct = static_cast<int>(json_number(e, "progress") * 100.0);
        message_ = kind + " " + std::to_string(pct) + " %" +
                   (json_text(e, "message").empty() ? "" : ": " + json_text(e, "message"));
      }
    } else {
      if (id == job_) job_ = 0;
      message_ = kind + " " + state + (json_text(e, "message").empty() ? "" : ": " + json_text(e, "message"));
      refresh();
    }
  } else if (type == "calibration_applied" || type == "room") {
    refresh();
  }
}

void RoomModel::on_read(const std::string& method, const Json&) {
  if (method == "room.proposal") proposal_ = true;
}

std::optional<std::string> RoomModel::on_refused_read(const std::string& method, const std::string&) {
  if (method == "room.proposal") {
    proposal_ = false;
    return "The room has not been measured: press m.";
  }
  return std::nullopt;
}

bool SystemModel::on_key(std::string_view t) {
  if (t == "d") {
    refresh();
    message_ = "checking";
  } else if (t == "t") {
    send("ownership.takeover", Json::object(), "taking the outputs from the desktop");
  } else if (t == "g") {
    send("ownership.release", Json::object(), "giving the outputs back to the desktop");
  } else if (t == "j") {
    const std::string next = next_of(kJackRoutes, jack_route_);
    jack_route_ = next;
    send("ownership.set_jack_route", Json{{"route", next}}, "headphone jack: " + next);
  } else if (t == "l") {
    const std::string next = next_of(kLatencyModes, latency_mode_);
    latency_mode_ = next;
    send("engine.set_latency_mode", Json{{"mode", next}}, "latency mode " + next);
  } else if (t == "e") {
    const std::string next = next_of(kQualities, quality_);
    quality_ = next;
    send("engine.set_resampler_quality", Json{{"quality", next}}, "resampler quality " + next);
  } else if (t == "s") {
    send("source.stop", Json::object(), "source stopped");
  } else if (t == "w") {
    if (zones_.size() < 2) {
      message_ = "one zone only (: zone create NAME)";
      return true;
    }
    const auto it = std::find(zones_.begin(), zones_.end(), zone_);
    const std::size_t at = it == zones_.end() ? 0 : static_cast<std::size_t>(it - zones_.begin());
    next_zone_ = zones_[(at + 1) % zones_.size()];
    message_ = "now talking to zone " + *next_zone_;
  } else if (t == "r") {
    refresh();
  } else {
    return false;
  }
  return true;
}

void SystemModel::on_event(const Json& e) {
  const std::string type = json_text(e, "type");
  if (type == "ownership_changed" || type == "zone_changed" || type == "source_changed" || type == "state" ||
      (type == "job" && (json_text(e, "kind") == "takeover" || json_text(e, "kind") == "release") &&
       (json_text(e, "state") == "done" || json_text(e, "state") == "failed")))
    refresh();
}

void SystemModel::on_read(const std::string& method, const Json& result) {
  if (method == "state.get") {
    const Json engine = json_object(result, "engine");
    latency_mode_ = json_text(engine, "latency_mode", latency_mode_);
    quality_ = json_text(engine, "resampler_quality", quality_);
    jack_route_ = json_text(json_object(result, "ownership"), "jack_route", jack_route_);
    return;
  }
  if (method != "zone.list") return;
  zones_.clear();
  for (const auto& z : result.value("zones", Json::array())) {
    if (const std::string n = json_text(z, "name"); !n.empty()) zones_.push_back(n);
  }
}

std::optional<std::string> SystemModel::take_zone() {
  auto z = std::move(next_zone_);
  next_zone_.reset();
  return z;
}

}  // namespace huysync::ctl
