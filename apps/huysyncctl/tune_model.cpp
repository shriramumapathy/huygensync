#include <algorithm>
#include <cmath>

#include "tune.hpp"

namespace huysync::ctl {
namespace {

using api::Json;

constexpr std::int64_t kSendEveryMs = 120;
constexpr std::int64_t kHoldMs = 400;
constexpr std::size_t kHistory = 24;

double number(const Json& j, const char* key) {
  return j.contains(key) && j[key].is_number() ? j[key].get<double>() : 0.0;
}
std::string text(const Json& j, const char* key) {
  return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : std::string();
}

// One escape sequence starting at bytes[i] (which is ESC); advances i past it.
std::optional<Key> escape(std::string_view bytes, std::size_t& i) {
  if (i + 1 >= bytes.size() || (bytes[i + 1] != '[' && bytes[i + 1] != 'O')) {
    ++i;
    return std::nullopt;
  }
  std::size_t end = i + 2;
  while (end < bytes.size() && (bytes[end] < '@' || bytes[end] > '~')) ++end;  // parameters, then a final
  if (end >= bytes.size()) {
    i = bytes.size();
    return std::nullopt;
  }
  const std::string_view params = bytes.substr(i + 2, end - i - 2);
  const bool fast = params.find(";2") != std::string_view::npos;  // Shift held
  const char final_byte = bytes[end];
  i = end + 1;
  switch (final_byte) {
    case 'A':
      return Key::kUp;
    case 'B':
      return Key::kDown;
    case 'C':
      return fast ? Key::kMoreFast : Key::kMore;
    case 'D':
      return fast ? Key::kLessFast : Key::kLess;
    default:
      return std::nullopt;
  }
}

std::optional<Key> plain(char c) {
  switch (c) {
    case 'k':
      return Key::kUp;
    case 'j':
      return Key::kDown;
    case 'h':
    case '-':
      return Key::kLess;
    case 'l':
    case '+':
    case '=':
      return Key::kMore;
    case 'H':
    case '_':
      return Key::kLessFast;
    case 'L':
      return Key::kMoreFast;
    case '1':
      return Key::kStep1;
    case '2':
      return Key::kStep2;
    case '3':
      return Key::kStep3;
    case '4':
      return Key::kStep4;
    case 'm':
      return Key::kMute;
    case 's':
      return Key::kSolo;
    case '0':
      return Key::kZero;
    case 'u':
      return Key::kUndo;
    case 'c':
      return Key::kClick;
    case 'q':
    case 3:  // Ctrl-C arrives as a byte in raw mode
    case 4:  // Ctrl-D
      return Key::kQuit;
    default:
      return std::nullopt;
  }
}

}  // namespace

std::vector<Key> decode_keys(std::string_view bytes) {
  std::vector<Key> keys;
  std::size_t i = 0;
  while (i < bytes.size()) {
    std::optional<Key> k;
    if (bytes[i] == '\x1b') {
      k = escape(bytes, i);
    } else {
      k = plain(bytes[i++]);
    }
    if (k) keys.push_back(*k);
  }
  return keys;
}

void TuneModel::update(const Json& t, std::int64_t now_ms) {
  if (t.contains("engine") && t["engine"].is_object()) engine_ = t["engine"];
  if (t.contains("group") && t["group"].is_object()) group_ = t["group"];
  if (!t.contains("devices") || !t["devices"].is_array()) return;
  const std::string selected_id = selected_ < outputs_.size() ? outputs_[selected_].id : std::string();
  std::vector<TuneOutput> next;
  for (const auto& d : t["devices"]) {
    if (!d.is_object()) continue;
    const std::string id = text(d, "id");
    if (id.empty()) continue;
    const auto old =
        std::find_if(outputs_.begin(), outputs_.end(), [&](const auto& o) { return o.id == id; });
    TuneOutput o;
    if (old != outputs_.end()) {
      o = *old;
    } else {
      o.id = id;
      o.lag_ms = o.initial_ms = number(d, "latency_ms");
    }
    o.name = text(d, "name");
    o.state = text(d, "state");
    o.error_ms = number(d, "sync_error_ms");
    o.queued_ms = number(d, "queued_ms");
    o.xruns = static_cast<std::int64_t>(number(d, "xruns"));
    if (now_ms >= o.hold_until_ms) {
      o.lag_ms = number(d, "latency_ms");
      o.lag_source = text(d, "latency_source");
      o.muted = d.value("muted", false);
      if (!o.unsent) o.target_ms.reset();
    }
    o.history.push_back(o.error_ms);
    while (o.history.size() > kHistory) o.history.pop_front();
    next.push_back(std::move(o));
  }
  outputs_ = std::move(next);
  const auto keep =
      std::find_if(outputs_.begin(), outputs_.end(), [&](const auto& o) { return o.id == selected_id; });
  selected_ = keep != outputs_.end() ? static_cast<std::size_t>(keep - outputs_.begin())
                                     : std::min(selected_, outputs_.empty() ? 0 : outputs_.size() - 1);
}

void TuneModel::set_target(TuneOutput& o, double ms) {
  o.target_ms = std::clamp(std::round(ms), 0.0, kMaxLagMs);
  o.unsent = true;
}

void TuneModel::nudge(double delta_ms) {
  if (selected_ >= outputs_.size()) return;
  TuneOutput& o = outputs_[selected_];
  if (delta_ms < 0.0 && o.shown_ms() <= 0.0) {
    message_ = "already 0: raise the other output's lag instead";
    return;
  }
  message_.clear();
  set_target(o, o.shown_ms() + delta_ms);
}

void TuneModel::mute(TuneOutput& o, bool muted) {
  if (o.muted == muted) return;
  o.muted = muted;
  o.muted_here = muted;
  immediate_.push_back({"output.mute", Json{{"id", o.id}, {"muted", muted}}});
}

void TuneModel::cycle_click() {
  click_ = (click_ + 1) % 3;
  if (click_ == 0) {
    immediate_.push_back({"source.select", Json{{"kind", "loopback"}}});
    message_ = "source: system audio";
  } else {
    const int period = click_ == 1 ? 2000 : 500;
    immediate_.push_back({"source.select", Json{{"kind", "click"}, {"params", Json{{"period_ms", period}}}}});
    message_ = click_ == 1 ? "source: a tick every 2 s (find which output is late, and roughly by how much)"
                           : "source: a tick every 0.5 s (fine adjustment)";
  }
}

void TuneModel::on_key(Key key) {
  const bool have = selected_ < outputs_.size();
  switch (key) {
    case Key::kQuit:
      quit_ = true;
      break;
    case Key::kUp:
      if (selected_ > 0) --selected_;
      break;
    case Key::kDown:
      if (selected_ + 1 < outputs_.size()) ++selected_;
      break;
    case Key::kLess:
      nudge(-step_ms());
      break;
    case Key::kMore:
      nudge(step_ms());
      break;
    case Key::kLessFast:
      nudge(-5.0 * step_ms());
      break;
    case Key::kMoreFast:
      nudge(5.0 * step_ms());
      break;
    case Key::kStep1:
    case Key::kStep2:
    case Key::kStep3:
    case Key::kStep4:
      step_ = static_cast<std::size_t>(static_cast<int>(key) - static_cast<int>(Key::kStep1));
      break;
    case Key::kZero:
      if (have) set_target(outputs_[selected_], 0.0);
      break;
    case Key::kUndo:
      if (have) set_target(outputs_[selected_], outputs_[selected_].initial_ms);
      break;
    case Key::kMute:
      if (have) mute(outputs_[selected_], !outputs_[selected_].muted);
      break;
    case Key::kSolo: {
      if (!have) break;
      bool alone = !outputs_[selected_].muted;
      for (std::size_t i = 0; i < outputs_.size(); ++i)
        alone = alone && (i == selected_ || outputs_[i].muted);
      // Solo again on the output that is already alone brings everything back.
      for (std::size_t i = 0; i < outputs_.size(); ++i) mute(outputs_[i], !alone && i != selected_);
      break;
    }
    case Key::kClick:
      cycle_click();
      break;
  }
}

std::vector<TuneRequest> TuneModel::take_requests(std::int64_t now_ms) {
  std::vector<TuneRequest> out = std::move(immediate_);
  immediate_.clear();
  if (now_ms - last_lag_send_ms_ < kSendEveryMs) return out;
  for (auto& o : outputs_) {
    if (!o.unsent || !o.target_ms) continue;
    o.unsent = false;
    o.hold_until_ms = now_ms + kHoldMs;
    last_lag_send_ms_ = now_ms;
    out.push_back({"output.set_latency", Json{{"id", o.id}, {"latency_ms", *o.target_ms}}});
  }
  return out;
}

std::vector<TuneRequest> TuneModel::closing_requests() const {
  std::vector<TuneRequest> out;
  for (const auto& o : outputs_) {
    if (o.muted && o.muted_here) out.push_back({"output.mute", Json{{"id", o.id}, {"muted", false}}});
  }
  if (click_ != 0) out.push_back({"source.select", Json{{"kind", "loopback"}}});
  return out;
}

void TuneModel::on_reply(const TuneRequest& request, const std::string& error, std::int64_t now_ms) {
  if (error.empty()) return;
  message_ = error;
  if (request.method == "source.select") click_ = 0;
  const std::string id = request.params.value("id", std::string());
  for (auto& o : outputs_) {
    if (o.id != id) continue;
    // Refused: show what the daemon really has again, from the next telemetry frame on.
    o.hold_until_ms = now_ms;
    if (!o.unsent) o.target_ms.reset();
  }
}

}  // namespace huysync::ctl
