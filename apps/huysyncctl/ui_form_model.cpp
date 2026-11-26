#include "ui_form_model.hpp"

#include <algorithm>
#include <cstdlib>

namespace huysync::ctl {
namespace {

using api::Json;

FormField text(std::string name, std::string label, bool optional = false) {
  return {std::move(name), std::move(label), FieldKind::kText, {}, optional, {}};
}
FormField number(std::string name, std::string label, bool optional = false) {
  return {std::move(name), std::move(label), FieldKind::kNumber, {}, optional, {}};
}
FormField choice(std::string name, std::string label, std::vector<std::string> choices) {
  std::string first = choices.front();
  return {std::move(name), std::move(label), FieldKind::kChoice, std::move(choices), false, std::move(first)};
}
// A choice that may be left out: its first entry is "-", sent as nothing.
FormField maybe(std::string name, std::string label, std::vector<std::string> choices) {
  choices.insert(choices.begin(), "-");
  return {std::move(name), std::move(label), FieldKind::kChoice, std::move(choices), true, "-"};
}
FormField json(std::string name, std::string label) {
  return {std::move(name), std::move(label), FieldKind::kJson, {}, false, {}};
}
FormField speaker(std::string name = "id", std::string label = "speaker id") {
  return text(std::move(name), std::move(label));
}

// A character to type: printable ASCII, or a byte of a UTF-8 sequence (they may arrive one by one).
bool printable(std::string_view t) {
  if (t.empty()) return false;
  const auto c = static_cast<unsigned char>(t[0]);
  return t.size() == 1 ? (c >= ' ' && c != 0x7F) : c >= 0xC0;
}

// A reply as lines: an object's members one per line, an array's items one per line, a value as it is.
std::vector<std::string> lines_of(const Json& j) {
  std::vector<std::string> out;
  const auto one = [](const Json& v) { return v.is_string() ? v.get<std::string>() : v.dump(); };
  if (j.is_object()) {
    for (const auto& [k, v] : j.items()) {
      if (v.is_array() && !v.empty()) {
        out.push_back(k + ":");
        for (const auto& item : v) out.push_back("  " + one(item));
      } else {
        out.push_back(k + ": " + one(v));
      }
    }
  } else if (j.is_array()) {
    for (const auto& item : j) out.push_back(one(item));
  } else {
    out.push_back(one(j));
  }
  if (out.empty()) out.push_back("done");
  return out;
}

}  // namespace

std::vector<FormAction> FormModel::catalogue(std::string_view section) {
  if (section == "Now") {
    return {
        {'n',
         "Rename the speaker",
         "device.rename",
         {speaker(), text("name", "new name (empty: its own)", true)}},
        {'t',
         "Fine trim of the speaker",
         "output.set_trim",
         {speaker(), number("trim_ms", "trim, ms (-500 to 500)")}},
        {'h',
         "Hearing profile of the speaker",
         "output.set_hearing",
         {speaker(), text("profile", "profile name", true), maybe("off", "turn it off", {"true", "false"})}},
        {'c',
         "Compressor of the zone",
         "group.set_compressor",
         {maybe("enabled", "on", {"true", "false"}), number("threshold_db", "threshold, dB (-60 to 0)", true),
          number("ratio", "ratio (1 to 20)", true), number("knee_db", "knee, dB", true),
          number("attack_ms", "attack, ms", true), number("release_ms", "release, ms", true),
          number("makeup_db", "makeup, dB", true)}},
        {'g',
         "Level of one source in the mix",
         "source.set_mix_gain",
         {number("index", "source number (0 to 7)"), number("gain", "gain (0 to 4)")}},
        {'s', "Save the zone as a profile", "group.save_profile", {text("name", "profile name")}},
        {'l', "Load a profile", "group.load_profile", {text("name", "profile name")}},
        {'p', "List the profiles", "group.list_profiles", {}},
        {'m', "The zone's members, as saved", "group.list", {}},
    };
  }
  if (section == "Speakers") {
    return {
        {'n',
         "Rename a speaker",
         "device.rename",
         {speaker(), text("name", "new name (empty: its own)", true)}},
        {'p', "Pair", "device.pair", {text("address", "Bluetooth address")}},
        {'c', "Connect", "device.connect", {text("address", "Bluetooth address")}},
        {'d', "Disconnect", "device.disconnect", {text("address", "Bluetooth address")}},
        {'t', "Trust", "device.trust", {text("address", "Bluetooth address")}},
        {'f', "Forget", "device.forget", {text("address", "Bluetooth address")}},
    };
  }
  if (section == "Sound") {
    return {
        {'s', "Save the sound as a scene", "scene.save", {text("name", "scene name")}},
        {'t',
         "Apply a scene every day",
         "scene.schedule",
         {text("name", "scene name"), text("at", "time, HH:MM (empty: never)", true)}},
        {'l',
         "Speaker layout",
         "group.set_layout",
         {choice("layout", "layout",
                 {"stereo", "party", "pair", "stereo_sub", "pair_sub", "3.0", "3.1", "5.0", "5.1"}),
          number("crossover_hz", "crossover, Hz", true), text("sub", "the sub's id", true)}},
        {'c',
         "Copy one speaker's equalizer to another",
         "output.copy_eq",
         {speaker("from", "from id"), speaker("to", "to id")}},
        {'r',
         "Frequency response of a speaker",
         "output.response",
         {speaker(), number("points", "points (2 to 512)", true)}},
        {'e', "The equalizer presets", "eq.presets", {}},
        {'h',
         "Play a hearing-check tone",
         "hearing.tone",
         {speaker(), number("hz", "frequency, Hz (125 to 8000)"),
          number("level_db", "level, dB (-100 to -6)"), maybe("ear", "ear", {"left", "right", "both"}),
          number("ms", "length, ms", true)}},
        {'v',
         "Save a hearing profile",
         "hearing.save",
         {text("name", "profile name"), json("points", "points, JSON: [{\"hz\":1000,\"level_db\":-40}]")}},
        {'i', "The hearing profiles", "hearing.list", {}},
        {'d',
         "Lip sync: correct the delay video is told",
         "lipsync.set_trim",
         {number("trim_ms", "correction, ms (-500 to 500)")}},
        {'k',
         "Lip sync: check a film's flashes and clicks",
         "lipsync.check",
         {json("video", "video, JSON array"), number("audio_t0_ms", "audio start, ms"),
          number("audio_step_ms", "audio step, ms"), json("audio", "audio, JSON array")}},
        // Watch: a video's picture on a screen or TV, its sound on the group.
        {'w', "Watch: open a video", "watch.open", {text("path", "the video's path")}},
        {'p', "Watch: play", "watch.play", {}},
        {'a', "Watch: pause", "watch.pause", {}},
        {'g', "Watch: go to a time", "watch.seek", {number("s", "seconds from the start")}},
        {'x', "Watch: stop and close", "watch.stop", {}},
        {'u', "Watch: where the picture can play", "watch.targets", {}},
        {'n', "Watch: show the picture on", "watch.show_on", {text("target", "screen, or a TV's id")}},
        {'y',
         "Watch: picture delay",
         "watch.picture_delay",
         {number("ms", "how late the screen shows it, ms")}},
    };
  }
  if (section == "Room") {
    return {
        {'s', "A job's state", "job.status", {number("job", "job number")}},
        {'c', "Cancel a job", "job.cancel", {number("job", "job number")}},
    };
  }
  if (section == "Tune") {
    return {
        {'t',
         "Fine trim of a speaker",
         "output.set_trim",
         {speaker(), number("trim_ms", "trim, ms (-500 to 500)")}},
    };
  }
  if (section == "System") {
    return {
        {'g', "The saved settings", "config.get", {}},
        {'c',
         "Change saved settings",
         "config.set",
         {json("values", "values, JSON: {\"group\":{\"auto_join\":false}}")}},
        {'z', "New zone", "zone.create", {text("name", "zone name (a-z, 0-9, -)")}},
        {'x', "Remove a zone", "zone.remove", {text("name", "zone name")}},
        {'r', "The phone remote", "remote.status", {}},
        {'p', "Pair a phone", "remote.pair", {}},
        {'i',
         "Invite a guest",
         "remote.invite",
         {choice("kind", "kind", {"listener", "speaker"}), text("output", "their headphones' id", true),
          text("name", "their name", true), number("hours", "hours (0 to 48)", true)}},
        {'v', "Revoke a phone", "remote.revoke", {text("id", "phone id")}},
        {'w', "The web UI's address", "system.web_url", {}},
        {'a', "AirPlay and Spotify receivers", "receivers.list", {}},
        {'h', "Home Assistant", "mqtt.status", {}},
        {'k',
         "Change a key",
         "shortcuts.set",
         {choice("ui", "interface", {"tui", "web"}), text("action", "action (night, mono, ...)"),
          text("key", "key")}},
        {'K', "Keys back to their defaults", "shortcuts.reset", {maybe("ui", "interface", {"tui", "web"})}},
        {'Q', "Stop the daemon", "engine.shutdown", {}, true},
    };
  }
  return {};
}

void FormModel::open_list(std::string_view section, const std::string& selected) {
  actions_ = catalogue(section);
  selected_ = selected;
  listing_ = !actions_.empty();
  picked_ = 0;
  editing_.reset();
  result_.clear();
  error_.clear();
  if (!listing_) error_ = "nothing more here";
}

void FormModel::pick(std::size_t i) {
  if (i >= actions_.size()) return;
  editing_ = actions_[i];
  listing_ = false;
  field_ = 0;
  confirming_ = false;
  error_.clear();
  for (auto& f : editing_->fields) {
    if (f.kind == FieldKind::kText && (f.name == "id" || f.name == "from") && f.value.empty())
      f.value = selected_;
  }
  // Nothing to ask: send at once (unless it asks to be sure first).
  if (editing_->fields.empty() && !editing_->confirm) send();
}

void FormModel::close() {
  listing_ = false;
  editing_.reset();
  confirming_ = false;
  result_.clear();
  error_.clear();
}

void FormModel::send() {
  if (!editing_) return;
  Json params = Json::object();
  for (const auto& f : editing_->fields) {
    const bool empty = f.value.empty() || (f.kind == FieldKind::kChoice && f.value == "-");
    if (empty) {
      if (f.optional) continue;  // left out: the daemon's default
      error_ = f.label + ": needed";
      return;
    }
    switch (f.kind) {
      case FieldKind::kText:
        params[f.name] = f.value;
        break;
      case FieldKind::kNumber: {
        char* end = nullptr;
        const double v = std::strtod(f.value.c_str(), &end);
        if (end == f.value.c_str() || *end != '\0') {
          error_ = f.label + ": not a number";
          return;
        }
        params[f.name] = v;
        break;
      }
      case FieldKind::kChoice:
        if (f.value == "true" || f.value == "false") {
          params[f.name] = f.value == "true";
        } else {
          params[f.name] = f.value;
        }
        break;
      case FieldKind::kJson: {
        const Json v = Json::parse(f.value, nullptr, false);
        if (v.is_discarded() || !(v.is_object() || v.is_array())) {
          error_ = f.label + ": not JSON";
          return;
        }
        params[f.name] = v;
        break;
      }
    }
  }
  // A name may be emptied on purpose: device.rename takes "" for its own name.
  if (editing_->method == "device.rename" && !params.contains("name")) params["name"] = "";
  out_.push_back({editing_->method, params});
  pending_ = editing_->method;
  title_ = editing_->label;
  result_ = {"sent…"};
  error_.clear();
  editing_.reset();
}

bool FormModel::on_key(std::string_view t) {
  if (!open()) return false;
  const bool enter = t == "\r" || t == "\n";
  if (t == "\x1b") {
    close();
    return true;
  }
  if (listing_) {
    if (t == "j" || t == "\x1b[B") {
      picked_ = std::min(picked_ + 1, actions_.size() - 1);
    } else if (t == "k" || t == "\x1b[A") {
      picked_ = picked_ > 0 ? picked_ - 1 : 0;
    } else if (enter) {
      pick(picked_);
    } else if (t.size() == 1) {
      for (std::size_t i = 0; i < actions_.size(); ++i) {
        if (actions_[i].key == t[0]) pick(i);
      }
    }
    return true;
  }
  if (!editing_) {  // a reply on show: any key closes it, and that key is not passed on
    close();
    return true;
  }
  auto& fields = editing_->fields;
  if (enter) {
    if (editing_->confirm && !confirming_) {
      confirming_ = true;
      return true;
    }
    send();
    return true;
  }
  confirming_ = false;
  if (fields.empty()) return true;
  FormField& f = fields[field_];
  if (t == "\t" || t == "\x1b[B") {
    field_ = (field_ + 1) % fields.size();
  } else if (t == "\x1b[Z" || t == "\x1b[A") {
    field_ = (field_ + fields.size() - 1) % fields.size();
  } else if (f.kind == FieldKind::kChoice && (t == "\x1b[C" || t == "\x1b[D" || t == " ")) {
    auto at = std::find(f.choices.begin(), f.choices.end(), f.value);
    const auto i = static_cast<std::size_t>(at - f.choices.begin());
    const std::size_t n = f.choices.size();
    f.value = f.choices[t == "\x1b[D" ? (i + n - 1) % n : (i + 1) % n];
  } else if (t == "\x7f" || t == "\b") {
    // One character back: a UTF-8 sequence whole.
    while (!f.value.empty() && (static_cast<unsigned char>(f.value.back()) & 0xC0) == 0x80)
      f.value.pop_back();
    if (!f.value.empty()) f.value.pop_back();
  } else if (f.kind != FieldKind::kChoice && printable(t) && f.value.size() < 2000) {
    f.value += t;
  }
  return true;
}

std::vector<TuneRequest> FormModel::take_requests() {
  std::vector<TuneRequest> out = std::move(out_);
  out_.clear();
  return out;
}

void FormModel::on_reply(const TuneRequest& request, const std::string& error) {
  if (!pending_ || request.method != *pending_ || error.empty()) return;
  pending_.reset();
  result_ = {"refused: " + error};
}

void FormModel::on_result(const TuneRequest& request, const api::Json& result) {
  if (!pending_ || request.method != *pending_) return;
  pending_.reset();
  result_ = lines_of(result);
}

}  // namespace huysync::ctl
