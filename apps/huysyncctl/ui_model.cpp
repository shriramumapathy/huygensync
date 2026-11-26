#include "ui_model.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::ctl {
namespace {

using api::Json;

constexpr std::int64_t kSendEveryMs = 60;
constexpr std::int64_t kHoldMs = 400;
constexpr std::size_t kHistory = 32;
constexpr double kPeakFallDbPerS = 12.0;
constexpr double kFloorDb = -120.0;

double number(const Json& j, const char* key, double fallback = 0.0) {
  return j.contains(key) && j[key].is_number() ? j[key].get<double>() : fallback;
}
std::string text(const Json& j, const char* key) {
  return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
}
bool flag(const Json& j, const char* key) {
  return j.contains(key) && j[key].is_boolean() && j[key].get<bool>();
}
// Two numbers from an array member, or the floor when it is not there.
std::array<double, 2> pair_of(const Json& j, const char* key) {
  std::array<double, 2> out{kFloorDb, kFloorDb};
  if (!j.contains(key) || !j[key].is_array()) return out;
  for (std::size_t i = 0; i < 2 && i < j[key].size(); ++i) {
    if (j[key][i].is_number()) out[i] = j[key][i].get<double>();
  }
  return out;
}
std::vector<double> numbers(const Json& j, const char* key, std::size_t limit) {
  std::vector<double> out;
  if (!j.contains(key) || !j[key].is_array()) return out;
  for (const auto& v : j[key]) {
    if (out.size() >= limit) break;
    out.push_back(v.is_number() ? v.get<double>() : kFloorDb);
  }
  return out;
}

// One key: an escape sequence up to its final byte, or a single byte.
// A terminal's answer to a query (DCS, OSC, APC, PM or SOS: ESC P, ], _, ^ or X, up to ESC \ or BEL) comes
// in as input. Read as keys, tmux's answer to FTXUI's cursor-shape query ("ESC P 1 $ r q0 q ESC \") held
// a q, and the interface quit as it opened. It is one token, which nothing takes.
bool is_terminal_reply(std::string_view token) {
  return token.size() >= 2 && token[0] == '\x1b' &&
         (token[1] == 'P' || token[1] == ']' || token[1] == '_' || token[1] == '^' || token[1] == 'X');
}

std::string_view next_token(std::string_view bytes, std::size_t& i) {
  const std::size_t start = i;
  if (is_terminal_reply(bytes.substr(i, 2))) {
    std::size_t end = i + 2;
    while (end < bytes.size()) {
      if (bytes[end] == '\x07') {
        ++end;
        break;
      }
      if (bytes[end] == '\x1b' && end + 1 < bytes.size() && bytes[end + 1] == '\\') {
        end += 2;
        break;
      }
      ++end;
    }
    i = end;
    return bytes.substr(start, end - start);
  }
  if (bytes[i] != '\x1b' || i + 1 >= bytes.size() || (bytes[i + 1] != '[' && bytes[i + 1] != 'O')) {
    ++i;
    return bytes.substr(start, 1);
  }
  std::size_t end = i + 2;
  while (end < bytes.size() && (bytes[end] < '@' || bytes[end] > '~')) ++end;
  i = std::min(end + 1, bytes.size());
  return bytes.substr(start, i - start);
}

void read_settings(UiOutput& o, const Json& d) {
  o.gain = number(d, "gain", 1.0);
  o.balance = number(d, "balance");
  o.muted = flag(d, "muted");
  o.solo = flag(d, "solo");
  o.inverted = flag(d, "inverted");
  o.route = text(d, "route");
  if (d.contains("matrix") && d["matrix"].is_object()) {
    const Json& m = d["matrix"];
    o.matrix = {number(m, "ll", 1.0), number(m, "lr"), number(m, "rl"), number(m, "rr", 1.0)};
  }
}

void read_measurements(UiOutput& o, const Json& d, double seconds) {
  o.name = text(d, "name");
  o.state = text(d, "state");
  o.lag_source = text(d, "latency_source");
  o.error_ms = number(d, "sync_error_ms");
  o.queued_ms = number(d, "queued_ms");
  o.lag_ms = number(d, "latency_ms");
  o.battery = d.contains("battery") && d["battery"].is_number() ? static_cast<int>(number(d, "battery")) : -1;
  o.trim_ppm = number(d, "trim_ppm");
  o.rate_hz = number(d, "rate");
  o.xruns = static_cast<std::int64_t>(number(d, "xruns"));
  o.resyncs = static_cast<std::int64_t>(number(d, "resyncs"));
  o.reconnects = static_cast<std::int64_t>(number(d, "reconnects"));
  const Json meter = d.contains("meter") && d["meter"].is_object() ? d["meter"] : Json::object();
  o.peak_db = pair_of(meter, "peak_db");
  o.rms_db = pair_of(meter, "rms_db");
  o.limiter_db = number(meter, "limiter_db");
  for (std::size_t c = 0; c < 2; ++c) {
    o.peak_hold_db[c] = std::max(o.peak_db[c], o.peak_hold_db[c] - kPeakFallDbPerS * seconds);
  }
  o.spectrum_db = numbers(d, "spectrum_db", 64);
  o.history.push_back(o.error_ms);
  while (o.history.size() > kHistory) o.history.pop_front();
}

}  // namespace

double json_number(const Json& j, const char* key, double fallback) { return number(j, key, fallback); }
std::string json_text(const Json& j, const char* key, std::string fallback) {
  return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : fallback;
}
Json json_object(const Json& j, const char* key) {
  return j.contains(key) && j[key].is_object() ? j[key] : Json::object();
}

std::string_view to_string(UiScreen screen) {
  switch (screen) {
    case UiScreen::kHome:
      return "Home";
    case UiScreen::kWatch:
      return "Watch";
    case UiScreen::kMixer:
      return "Details";
    case UiScreen::kTune:
      return "Tune";
    case UiScreen::kSound:
      return "Sound";
    case UiScreen::kSpeakers:
      return "Speakers";
    case UiScreen::kRoom:
      return "Room";
    case UiScreen::kSettings:
      return "Settings";
  }
  return "";
}

double UiModel::gain_to_db(double gain) {
  if (gain <= 0.0) return kSilentDb;
  return std::max(kSilentDb, 20.0 * std::log10(gain));
}

double UiModel::step_gain(double gain, int steps) {
  const double db = std::round(gain_to_db(gain) * 10.0) / 10.0 + kVolumeStepDb * steps;
  if (db <= kSilentDb) return 0.0;
  return std::min(kMaxGain, std::pow(10.0, db / 20.0));
}

const std::string& UiModel::message() const {
  // The Devices screen keeps its own: it hears the outcome of its requests, refusals included.
  if (screen_ == UiScreen::kSpeakers && !devices_.message().empty()) return devices_.message();
  if (!message_.empty()) return message_;
  switch (screen_) {
    case UiScreen::kRoom:
      return room_.message();
    case UiScreen::kSettings:
      return system_.message();
    case UiScreen::kWatch:
      return watch_.message();
    case UiScreen::kTune:
      return tune_.message();
    case UiScreen::kSound:
      return !sound_.message().empty() && eq_.message().empty() ? sound_.message() : eq_.message();
    case UiScreen::kSpeakers:
      return devices_.message();
    case UiScreen::kHome:
      return sound_.message();
    default:
      return message_;
  }
}

UiOutput* UiModel::current() { return selected_ < outputs_.size() ? &outputs_[selected_] : nullptr; }

void UiModel::update(const Json& t, std::int64_t now_ms) {
  tune_.update(t, now_ms);
  sound_.update(t);
  eq_.update(t, now_ms);
  if (t.contains("engine") && t["engine"].is_object()) engine_ = t["engine"];
  if (t.contains("watch")) watch_.on_telemetry(t["watch"]);
  if (t.contains("group") && t["group"].is_object()) {
    group_ = t["group"];
    devices_.on_group(group_);
  }
  if (t.contains("spectrum_hz")) spectrum_hz_ = numbers(t, "spectrum_hz", 64);
  if (!master_unsent_ && !master_changed_ && now_ms >= master_hold_until_ms_)
    master_ = number(engine_, "volume", master_);
  const double seconds = last_update_ms_ < 0
                             ? 0.0
                             : static_cast<double>(std::max<std::int64_t>(0, now_ms - last_update_ms_)) / 1e3;
  last_update_ms_ = now_ms;
  if (!t.contains("devices") || !t["devices"].is_array()) return;

  const std::string selected_id = selected_ < outputs_.size() ? outputs_[selected_].id : std::string();
  std::vector<UiOutput> next;
  for (const auto& d : t["devices"]) {
    if (!d.is_object()) continue;
    const std::string id = text(d, "id");
    if (id.empty()) continue;
    const auto old =
        std::find_if(outputs_.begin(), outputs_.end(), [&](const auto& o) { return o.id == id; });
    UiOutput o;
    const bool known = old != outputs_.end();
    if (known) o = *old;
    o.id = id;
    // A value changed here stays on the screen until the daemon had time to report it back.
    if (!known || (o.unsent == 0 && !o.changed && now_ms >= o.hold_until_ms)) read_settings(o, d);
    read_measurements(o, d, seconds);
    next.push_back(std::move(o));
  }
  outputs_ = std::move(next);
  double lo = 0.0;
  double hi = 0.0;
  for (std::size_t i = 0; i < outputs_.size(); ++i) {
    lo = i == 0 ? outputs_[i].error_ms : std::min(lo, outputs_[i].error_ms);
    hi = i == 0 ? outputs_[i].error_ms : std::max(hi, outputs_[i].error_ms);
  }
  // One value per half second, the worst in it: 120 make a minute.
  if (spread_history_.empty() || now_ms - spread_at_ms_ >= 500) {
    spread_history_.push_back(hi - lo);
    spread_at_ms_ = now_ms;
  } else {
    spread_history_.back() = std::max(spread_history_.back(), hi - lo);
  }
  constexpr std::size_t kSpreadValues = 120;
  while (spread_history_.size() > kSpreadValues) spread_history_.pop_front();
  const auto keep =
      std::find_if(outputs_.begin(), outputs_.end(), [&](const auto& o) { return o.id == selected_id; });
  selected_ = keep != outputs_.end() ? static_cast<std::size_t>(keep - outputs_.begin())
                                     : std::min(selected_, outputs_.empty() ? 0 : outputs_.size() - 1);
  sync_selection();
}

// The two models each have a selected output; the screen in front decides and the other follows.
void UiModel::sync_selection() {
  if (screen_ == UiScreen::kTune) {
    selected_ = tune_.selected();
  } else {
    tune_.select(selected_);
  }
}

void UiModel::on_input(std::string_view bytes) {
  std::size_t i = 0;
  while (i < bytes.size()) on_token(next_token(bytes, i));
}

void UiModel::on_token(std::string_view token) {
  if (is_terminal_reply(token)) return;
  if (command_.on_key(token)) return;
  if (form_.on_key(token)) return;  // an open list or form takes every key, q and the digits included
  if (keys_open_) {                 // the overlay is read, not used: any key closes it, and q still quits
    keys_open_ = false;
    if (token == "q") quit_ = true;
    return;
  }
  if (token == "?") {
    keys_open_ = true;
    return;
  }
  if (token == ":") {
    command_.open();
    return;
  }
  if (token == "o") {
    const UiScreen section = screen_ == UiScreen::kMixer ? UiScreen::kHome : screen_;
    form_.open_list(to_string(section), selected_ < outputs_.size() ? outputs_[selected_].id : std::string());
    return;
  }
  if (on_global(token)) return;
  if (screen_ == UiScreen::kRoom) {
    if (room_.on_key(token, selected_ < outputs_.size() ? outputs_[selected_].id : std::string())) {
      message_.clear();
    } else if (token == "j" || token == "\x1b[B") {
      select(selected_ + 1);
    } else if (token == "k" || token == "\x1b[A") {
      if (selected_ > 0) select(selected_ - 1);
    }
    return;
  }
  if (screen_ == UiScreen::kSettings) {
    if (system_.on_key(token)) message_.clear();
    return;
  }
  if (screen_ == UiScreen::kWatch) {
    if (token == "w") {  // straight to the path: the screen's actions list, at its first entry
      form_.open_list("Watch", std::string());
      form_.on_key("w");
      return;
    }
    if (watch_.on_key(token)) message_.clear();
    return;
  }
  if (screen_ == UiScreen::kTune) {
    // The digits are the sections here as everywhere; the step is , (smaller) and . (larger).
    if (token == "," || token == ".") {
      const std::size_t at = tune_.step_index();
      const std::size_t to = token == "," ? (at > 0 ? at - 1 : 0) : std::min<std::size_t>(at + 1, 3);
      constexpr Key kStepKeys[] = {Key::kStep1, Key::kStep2, Key::kStep3, Key::kStep4};
      tune_.on_key(kStepKeys[to]);
      return;
    }
    for (const auto key : decode_keys(token)) tune_.on_key(key);
    sync_selection();
    return;
  }
  if (screen_ == UiScreen::kSound) {
    if (token == "s") {
      sound_.next_scene();
      message_.clear();
      return;
    }
    on_eq_key(token);
    return;
  }
  if (screen_ == UiScreen::kSpeakers) {
    devices_.on_key(token);
    return;
  }
  if (screen_ == UiScreen::kMixer && (token == "\x1b" || token == "\r" || token == "\n")) {
    show(UiScreen::kHome);  // back from the details
    return;
  }
  if (screen_ == UiScreen::kHome) {
    if (on_now_key(token)) return;
    const std::string translated = translate_shortcut(token);
    if (translated.empty()) return;
    if (sound_.on_key(translated)) {
      message_.clear();  // what the key did is the sound model's message now
      return;
    }
  }
  on_mixer_key(token);
}

// Now's own keys: Enter opens the selected speaker's details, r measures it, x removes it from the zone
// (asked once: x again removes, any other key keeps it). The digits are the sections, not scenes.
bool UiModel::on_now_key(std::string_view t) {
  const bool again = confirm_remove_;
  confirm_remove_ = false;
  UiOutput* o = current();
  if (t.size() == 1 && t[0] >= '0' && t[0] <= '9') return t != "0";  // 0 resets the volume below
  if (t == "\r" || t == "\n") {  // Enter, as a terminal sends it and as FTXUI passes it on
    if (o) show(UiScreen::kMixer);
    return true;
  }
  if (t == "r" && o) {
    immediate_.push_back({"calibration.start", api::Json{{"devices", api::Json::array({o->id})}}});
    message_ = "measuring " + (o->name.empty() ? o->id : o->name) + ": a sweep plays";
    return true;
  }
  if (t == "x" && o) {
    if (again) {
      immediate_.push_back({"group.remove", api::Json{{"id", o->id}}});
      message_ = (o->name.empty() ? o->id : o->name) + " leaves the zone; it stays paired";
    } else {
      confirm_remove_ = true;
      message_ =
          "x again removes " + (o->name.empty() ? o->id : o->name) + " from the zone; any other key keeps it";
    }
    return true;
  }
  return false;
}

// The arrows belong to the bands here; the output is chosen with j and k.
void UiModel::on_eq_key(std::string_view t) {
  message_.clear();
  if (t == "k") {
    if (selected_ > 0) select(selected_ - 1);
  } else if (t == "j") {
    select(selected_ + 1);
  } else {
    eq_.on_key(t, selected_);
  }
}

void UiModel::select(std::size_t output) {
  if (output >= outputs_.size()) return;
  selected_ = output;
  tune_.select(output);
}

void UiModel::focus(MixControl control) {
  control_ = control;
  if (screen_ == UiScreen::kHome) screen_ = UiScreen::kMixer;
}

void UiModel::select_band(std::size_t band) { eq_.select_band(band, selected_); }

void UiModel::adjust(int steps) {
  if (steps == 0) return;
  if (screen_ == UiScreen::kTune) {
    for (int i = 0; i < std::abs(steps); ++i) tune_.on_key(steps > 0 ? Key::kMore : Key::kLess);
  } else if (screen_ == UiScreen::kHome) {
    adjust_master(steps);
  } else if (screen_ == UiScreen::kSound) {
    eq_.adjust_gain(steps, selected_);
  } else if (auto* o = current()) {
    adjust_control(*o, steps);
  }
}

void UiModel::adjust_master(int steps) {
  master_ = step_gain(master_, steps);
  master_unsent_ = true;
  master_changed_ = true;
}

std::string UiModel::shortcut(std::string_view action, std::string_view fallback) const {
  const auto it = shortcuts_.find(std::string(action));
  return it == shortcuts_.end() ? std::string(fallback) : it->second.second;
}

std::string UiModel::translate_shortcut(std::string_view token) const {
  for (const auto& [action, keys] : shortcuts_) {
    if (token == keys.second) return keys.first;
  }
  for (const auto& [action, keys] : shortcuts_) {
    if (token == keys.first && keys.first != keys.second) return {};
  }
  return std::string(token);
}

std::vector<TuneRequest> UiModel::take_requests(std::int64_t now_ms) {
  std::vector<TuneRequest> out = std::move(immediate_);
  immediate_.clear();
  if (shortcuts_stale_) {
    out.push_back({"shortcuts.get", Json::object()});
    shortcuts_stale_ = false;
  }
  for (auto& r : tune_.take_requests(now_ms)) out.push_back(std::move(r));
  for (auto& r : eq_.take_requests(now_ms)) out.push_back(std::move(r));
  for (auto& r : devices_.take_requests(now_ms)) out.push_back(std::move(r));
  for (auto& r : sound_.take_requests()) out.push_back(std::move(r));
  for (auto& r : command_.take_requests()) out.push_back(std::move(r));
  for (auto& r : form_.take_requests()) out.push_back(std::move(r));
  for (auto& r : room_.take_requests()) out.push_back(std::move(r));
  for (auto& r : system_.take_requests()) out.push_back(std::move(r));
  for (auto& r : watch_.take_requests()) out.push_back(std::move(r));
  const bool due = now_ms - last_send_ms_ >= kSendEveryMs;
  for (auto& o : outputs_) {
    if (o.changed) o.hold_until_ms = now_ms + kHoldMs;
    o.changed = o.unsent != 0 && !due;
    if (!due || o.unsent == 0) continue;
    if ((o.unsent & kVolumeBit) != 0U)
      out.push_back({"output.set_gain", Json{{"id", o.id}, {"gain", o.gain}}});
    if ((o.unsent & kBalanceBit) != 0U)
      out.push_back({"output.set_balance", Json{{"id", o.id}, {"balance", o.balance}}});
    if ((o.unsent & kMatrixBit) != 0U) {
      out.push_back({"output.set_matrix", Json{{"id", o.id},
                                               {"ll", o.matrix[0]},
                                               {"lr", o.matrix[1]},
                                               {"rl", o.matrix[2]},
                                               {"rr", o.matrix[3]}}});
    }
    o.unsent = 0;
    last_send_ms_ = now_ms;
  }
  if (master_changed_) master_hold_until_ms_ = now_ms + kHoldMs;
  master_changed_ = master_unsent_ && !due;
  if (due && master_unsent_) {
    out.push_back({"group.set_volume", Json{{"gain", master_}}});
    master_unsent_ = false;
    last_send_ms_ = now_ms;
  }
  return out;
}

void UiModel::on_reply(const TuneRequest& request, const std::string& error, std::int64_t now_ms) {
  tune_.on_reply(request, error, now_ms);
  eq_.on_reply(request, error, now_ms);
  devices_.on_reply(request, error);
  sound_.on_reply(request, error);
  command_.on_reply(request, error);
  form_.on_reply(request, error);
  room_.on_reply(request, error);
  system_.on_reply(request, error);
  watch_.on_reply(request, error);
  if (error.empty()) return;
  // The panels and the command line show their own refusals.
  if (screen_ == UiScreen::kRoom || screen_ == UiScreen::kSettings || !command_.output().empty() ||
      form_.open())
    return;
  message_ = error;
  // Refused: show what the daemon really has again, from the next telemetry frame on.
  if (request.method == "group.set_volume") master_hold_until_ms_ = now_ms;
  const std::string id = request.params.value("id", std::string());
  for (auto& o : outputs_) {
    if (o.id == id) o.hold_until_ms = now_ms;
  }
}

void UiModel::on_result(const TuneRequest& request, const Json& result) {
  if (request.method == "device.list") devices_.on_list(result);
  if (request.method == "shortcuts.get") {
    shortcuts_.clear();
    for (const auto& a : result.value("actions", Json::array())) {
      const std::string key = json_text(a, "tui");
      const std::string def = json_text(a, "default_tui");
      // One printable character each, as the daemon checks; anything else is left out.
      if (key.size() == 1 && def.size() == 1 && key[0] > ' ' && key[0] <= '~')
        shortcuts_[json_text(a, "id")] = {def, key};
    }
  }
  sound_.on_result(request, result);
  command_.on_result(request, result);
  form_.on_result(request, result);
  room_.on_result(request, result);
  system_.on_result(request, result);
  watch_.on_result(request, result);
}

void UiModel::on_event(const Json& event) {
  if (json_text(event, "type") == "shortcuts_changed") shortcuts_stale_ = true;
  if (json_text(event, "type") == "self_heal" && group_.is_object()) {
    // The microphone indicator follows the checks as they start and end.
    const auto& id = json_text(event, "id");
    if (event.value("listening", false)) {
      group_["self_heal"]["listening"] = id;
    } else if (group_.contains("self_heal") && group_["self_heal"].is_object()) {
      group_["self_heal"].erase("listening");
    }
  }
  if (json_text(event, "type") == "battery") {
    // "Kitchen radio is at 18 %, about 40 minutes left": the daemon's words, printable ASCII only.
    std::string text;
    for (const char ch : json_text(event, "text")) {
      if (static_cast<unsigned char>(ch) >= 0x20 && ch != 0x7f && text.size() < 160) text += ch;
    }
    if (!text.empty()) message_ = text;
  }
  devices_.on_event(event);
  room_.on_event(event);
  system_.on_event(event);
  watch_.on_event(event);
}

std::vector<TuneRequest> UiModel::closing_requests() const {
  std::vector<TuneRequest> out = tune_.closing_requests();
  for (const auto& o : outputs_) {
    if (o.solo && o.soloed_here) out.push_back({"output.solo", Json{{"id", o.id}, {"solo", false}}});
  }
  for (auto& r : eq_.closing_requests()) out.push_back(std::move(r));
  return out;
}

}  // namespace huysync::ctl
