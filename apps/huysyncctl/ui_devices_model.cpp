#include "ui_devices_model.hpp"

#include "ui_model.hpp"

namespace huysync::ctl {
namespace {

using api::Json;

bool flag(const Json& j, const char* key, bool fallback = false) {
  return j.contains(key) && j[key].is_boolean() ? j[key].get<bool>() : fallback;
}
std::optional<int> whole(const Json& j, const char* key, int lo, int hi) {
  if (!j.contains(key) || !j[key].is_number()) return std::nullopt;
  const double v = j[key].get<double>();
  if (v < lo || v > hi) return std::nullopt;  // the daemon validates it; this is a display, not a trust
  return static_cast<int>(v);
}
// Codec names the daemon uses; anything else is shown as it is but never sent back.
std::string shown(const DeviceRow& r) { return r.name.empty() ? r.id : r.name; }
bool known_codec(const std::string& c) {
  return c == "sbc" || c == "aac" || c == "aptx" || c == "aptx_hd" || c == "ldac";
}
void read_codecs(const Json& d, DeviceRow& r) {
  // A codec we have no name for ("FastStream") is shown by BlueALSA's name: printable ASCII, 16 at most.
  for (const char ch : json_text(d, "codec")) {
    if (ch >= 0x20 && ch < 0x7f && r.codec.size() < 16) r.codec += ch;
  }
  if (const auto it = d.find("codecs"); it != d.end() && it->is_array()) {
    for (const auto& c : *it) {
      if (c.is_string() && known_codec(c.get<std::string>())) r.codecs.push_back(c.get<std::string>());
    }
  }
  for (const char ch : json_text(d, "codec_reason")) {
    if (ch >= 0x20 && ch < 0x7f && r.codec_reason.size() < 60) r.codec_reason += ch;
  }
}

}  // namespace

void DevicesModel::set_visible(bool visible) {
  if (visible && !visible_) stale_ = true;
  visible_ = visible;
}

void DevicesModel::on_list(const Json& result) {
  if (!result.is_object()) return;
  const std::string keep = selected_ < rows_.size() ? rows_[selected_].id : std::string();
  std::vector<DeviceRow> next;
  for (const auto& d : result.value("outputs", Json::array())) {
    if (!d.is_object()) continue;
    DeviceRow r;
    r.id = json_text(d, "id");
    if (r.id.empty()) continue;
    r.name = json_text(d, "name");
    r.type = json_text(d, "kind");
    r.in_group = flag(d, "in_group");
    r.known = flag(d, "known");
    r.battery = whole(d, "battery", 0, 100);
    read_codecs(d, r);
    next.push_back(std::move(r));
  }
  for (const auto& d : result.value("bluetooth", Json::array())) {
    if (!d.is_object()) continue;
    DeviceRow r;
    r.kind = DeviceRow::Kind::kBluetooth;
    r.id = json_text(d, "address");
    if (r.id.empty()) continue;
    r.name = json_text(d, "name");
    r.paired = flag(d, "paired");
    r.trusted = flag(d, "trusted");
    r.connected = flag(d, "connected");
    r.audio_sink = flag(d, "audio_sink", true);
    r.battery = whole(d, "battery", 0, 100);
    r.rssi = whole(d, "rssi", -127, 20);
    read_codecs(d, r);
    next.push_back(std::move(r));
  }
  rows_ = std::move(next);
  loaded_ = true;
  selected_ = 0;
  for (std::size_t i = 0; i < rows_.size(); ++i) {
    if (rows_[i].id == keep) selected_ = i;
  }
}

void DevicesModel::on_event(const Json& event) {
  const std::string type = json_text(event, "type");
  if (type == "device_changed" || type == "group_changed") {
    stale_ = true;
    if (type == "device_changed" && json_text(event, "change") == "added") {
      const std::string name = json_text(event, "name", json_text(event, "id"));
      message_ = event.value("in_group", false) ? name + " joined the group"
                 : event.value("known", false)  ? name + " is back"
                                                : name + " appeared: press a to add it";
    }
  } else if (type == "codec_changed") {
    stale_ = true;
    const std::string id = json_text(event, "id");
    std::string name = id;
    for (const auto& r : rows_) {
      if (r.id == id && !r.name.empty()) name = r.name;
    }
    message_ = name + " now plays " + json_text(event, "codec") +
               (event.contains("job")       ? ": measuring it again"
                : event.contains("measure") ? ": measure it again (Room, v)"
                                            : "");
  } else if (type == "job" && event.contains("address")) {
    // Bluetooth jobs: pair, connect, ... and the scan.
    const std::string state = json_text(event, "state");
    if (state == "done" || state == "failed") {
      stale_ = true;
      std::string what = json_text(event, "op") + " " + json_text(event, "address") + ": " + state;
      if (const std::string why = json_text(event, "message"); !why.empty()) what += " (" + why + ")";
      message_ = what;
    }
  }
}

void DevicesModel::on_group(const Json& group) {
  auto_join_ = flag(group, "auto_join", auto_join_);
  if (group.contains("codec_policy")) codecs_auto_ = json_text(group, "codec_policy") == "auto";
  if (group.contains("self_heal") && group["self_heal"].is_object())
    self_heal_ = group["self_heal"].value("enabled", self_heal_);
}

void DevicesModel::select(std::size_t row) {
  if (row < rows_.size()) selected_ = row;
}

void DevicesModel::on_key(std::string_view t) {
  if (t == "k" || t == "\x1b[A" || t == "\x1bOA") {
    if (selected_ > 0) --selected_;
  } else if (t == "j" || t == "\x1b[B" || t == "\x1bOB") {
    select(selected_ + 1);
  } else if (t == "s") {
    scanning_ = !scanning_;
    immediate_.push_back({"device.scan", Json{{"on", scanning_}}});
    message_ = scanning_ ? "looking for Bluetooth devices…" : "stopped looking";
  } else if (t == "A") {
    auto_join_ = !auto_join_;
    immediate_.push_back({"group.configure", Json{{"auto_join", auto_join_}}});
  } else if (t == "C") {
    codecs_auto_ = !codecs_auto_;
    immediate_.push_back({"group.configure", Json{{"codec_policy", codecs_auto_ ? "auto" : "fixed"}}});
  } else if (t == "S") {
    self_heal_ = !self_heal_;
    immediate_.push_back({"group.configure", Json{{"self_heal", self_heal_}}});
  } else if (t == "g") {
    stale_ = true;
  } else if (t == "v") {
    if (selected_ < rows_.size()) next_codec(rows_[selected_]);
  } else if (t == "a" || t == "\r" || t == "r" || t == "x" || t == "p" || t == "c" || t == "d" || t == "t" ||
             t == "f") {
    act(t);
  }
}

void DevicesModel::bluetooth(const DeviceRow& r, const char* op) {
  immediate_.push_back({std::string("device.") + op, Json{{"address", r.id}}});
  message_ = std::string(op) + " " + r.id + "…";
}

void DevicesModel::next_codec(const DeviceRow& r) {
  if (r.codecs.size() < 2) {
    message_ =
        r.codecs.empty() ? "no codec choice for " + shown(r) : shown(r) + " offers only " + r.codecs.front();
    return;
  }
  std::size_t i = 0;
  while (i < r.codecs.size() && r.codecs[i] != r.codec) ++i;
  const std::string& next = r.codecs[(i + 1) % r.codecs.size()];
  immediate_.push_back({"device.set_codec", Json{{"id", r.id}, {"codec", next}}});
  message_ = "switching " + shown(r) + " to " + next + "… it drops out for a moment";
}

void DevicesModel::act(std::string_view a) {
  if (selected_ >= rows_.size()) return;
  const DeviceRow& r = rows_[selected_];
  if (r.kind == DeviceRow::Kind::kOutput) {
    if ((a == "a" || a == "\r") && !r.in_group) {
      immediate_.push_back({"group.add", Json{{"id", r.id}}});
    } else if ((a == "r" || a == "x" || a == "\r") && r.in_group) {
      immediate_.push_back({"group.remove", Json{{"id", r.id}}});
    }
    return;
  }
  if (a == "p" || (a == "\r" && !r.paired)) {
    bluetooth(r, "pair");
  } else if (a == "c" || (a == "\r" && !r.connected)) {
    bluetooth(r, "connect");
  } else if (a == "d" || (a == "\r" && r.connected)) {
    bluetooth(r, "disconnect");
  } else if (a == "t") {
    bluetooth(r, "trust");
  } else if (a == "f") {
    bluetooth(r, "forget");
  }
}

std::vector<TuneRequest> DevicesModel::take_requests(std::int64_t now_ms) {
  std::vector<TuneRequest> out = std::move(immediate_);
  immediate_.clear();
  if (visible_ && (stale_ || now_ms - last_list_ms_ >= kRefreshMs)) {
    out.push_back({"device.list", Json::object()});
    stale_ = false;
    last_list_ms_ = now_ms;
  }
  return out;
}

void DevicesModel::on_reply(const TuneRequest& request, const std::string& error) {
  const bool ours = request.method.starts_with("device.") || request.method == "group.add" ||
                    request.method == "group.remove" ||
                    (request.method == "group.configure" &&
                     (request.params.contains("auto_join") || request.params.contains("codec_policy") ||
                      request.params.contains("self_heal")));
  if (!ours) return;
  if (!error.empty()) {
    message_ = error;
    if (request.method == "device.scan") scanning_ = false;
    if (request.method == "group.configure") {  // put back what the daemon has
      if (request.params.contains("auto_join")) auto_join_ = !auto_join_;
      if (request.params.contains("codec_policy")) codecs_auto_ = !codecs_auto_;
      if (request.params.contains("self_heal")) self_heal_ = !self_heal_;
    }
    return;
  }
  if (request.method != "device.list") stale_ = true;
  if (request.method == "group.configure" && request.params.contains("auto_join")) {
    message_ = auto_join_ ? "auto-join on: outputs the group had join again when they appear"
                          : "auto-join off: outputs that appear are only announced";
  }
  if (request.method == "group.configure" && request.params.contains("self_heal")) {
    message_ = self_heal_
                   ? "self-heal on: timing is checked quietly while music plays; the microphone listens"
                   : "self-heal off: the microphone stays off during playback";
  }
  if (request.method == "group.configure" && request.params.contains("codec_policy")) {
    message_ =
        codecs_auto_ ? "codecs auto: chosen so the group fits the radio" : "codecs fixed: as you set them";
  }
}

}  // namespace huysync::ctl
