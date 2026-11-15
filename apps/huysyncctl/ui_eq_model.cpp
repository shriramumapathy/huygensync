#include "ui_eq_model.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "huysync/dsp/eq_presets.hpp"
#include "huysync/dsp/layout.hpp"
#include "huysync/dsp/response.hpp"

namespace huysync::ctl {
namespace {

using api::Json;

constexpr std::int64_t kSendEveryMs = 60;
constexpr std::int64_t kHoldMs = 400;
constexpr double kMinHz = 20.0;
constexpr double kMaxHz = 20000.0;
constexpr double kMinQ = 0.1;
constexpr double kMaxQ = 20.0;
constexpr double kMinGainDb = -24.0;
constexpr double kMaxGainDb = 12.0;
constexpr double kRate = 48000.0;  // the timeline's; the curve is the same to the eye at any rate

double number(const Json& j, const char* key, double fallback) {
  return j.contains(key) && j[key].is_number() ? j[key].get<double>() : fallback;
}
std::string text(const Json& j, const char* key, std::string fallback) {
  return j.contains(key) && j[key].is_string() ? j[key].get<std::string>() : fallback;
}
bool flag(const Json& j, const char* key) {
  return j.contains(key) && j[key].is_boolean() && j[key].get<bool>();
}

// Three significant figures: what the screen shows is what is sent.
double tidy(double v) {
  if (v <= 0.0) return 0.0;
  const double unit = std::pow(10.0, std::floor(std::log10(v)) - 2.0);
  return std::round(v / unit) * unit;
}

double step_hz(double hz, double octaves) {
  return std::clamp(tidy(hz * std::pow(2.0, octaves)), kMinHz, kMaxHz);
}

// Bands as the daemon reports them; anything that is not a band in range is left out.
std::vector<dsp::EqBand> read_bands(const Json& j, const char* key) {
  std::vector<dsp::EqBand> out;
  if (!j.contains(key) || !j[key].is_array()) return out;
  for (const auto& b : j[key]) {
    if (out.size() >= dsp::kMaxEqBands) break;
    if (!b.is_object()) continue;
    const auto type = dsp::band_type_from_string(text(b, "type", ""));
    if (!type) continue;
    out.push_back(dsp::EqBand{
        true, *type, static_cast<float>(std::clamp(number(b, "frequency_hz", 1000.0), kMinHz, kMaxHz)),
        static_cast<float>(std::clamp(number(b, "q", 1.0), kMinQ, kMaxQ)),
        static_cast<float>(std::clamp(number(b, "gain_db", 0.0), kMinGainDb, kMaxGainDb))});
  }
  return out;
}

Json bands_json(const std::vector<dsp::EqBand>& bands) {
  // A float printed as a double shows digits nobody set.
  const auto plain = [](float v) { return std::round(static_cast<double>(v) * 1e3) / 1e3; };
  Json out = Json::array();
  for (const auto& b : bands) {
    out.push_back(Json{{"type", std::string(dsp::to_string(b.type))},
                       {"frequency_hz", plain(b.frequency_hz)},
                       {"q", plain(b.q)},
                       {"gain_db", plain(b.gain_db)}});
  }
  return out;
}

dsp::EqSettings settings_of(const std::vector<dsp::EqBand>& bands) {
  dsp::EqSettings s;
  for (std::size_t i = 0; i < bands.size() && i < dsp::kMaxEqBands; ++i) s.bands[i] = bands[i];
  return s;
}

std::vector<dsp::EqBand> bands_of(const dsp::EqSettings& s) {
  std::vector<dsp::EqBand> out;
  for (const auto& b : s.bands) {
    if (b.enabled) out.push_back(b);
  }
  return out;
}

void read_eq(EqEdit& e, const Json& j, const char* bands, const char* bypass, const char* preset) {
  e.bands = read_bands(j, bands);
  e.bypass = flag(j, bypass);
  e.preset = text(j, preset, "custom");
}

void read_crossover(EqOutput& o, const Json& d) {
  const Json x = d.contains("crossover") && d["crossover"].is_object() ? d["crossover"] : Json::object();
  const auto hz = [&x](const char* key) {
    const double v = number(x, key, 0.0);
    return static_cast<float>(v <= 0.0 ? 0.0 : std::clamp(v, kMinHz, kMaxHz));
  };
  o.crossover.high_pass_hz = hz("high_pass_hz");
  o.crossover.low_pass_hz = hz("low_pass_hz");
  o.crossover.slope_db = number(x, "slope_db", 24.0) == 48.0 ? std::uint8_t{48} : std::uint8_t{24};
  o.role = text(d, "role", "custom");
}

bool is_shifted(std::string_view t) { return t.size() > 3 && t.find(";2") != std::string_view::npos; }

}  // namespace

EqOutput* EqModel::at(std::size_t output) { return output < outputs_.size() ? &outputs_[output] : nullptr; }

EqEdit* EqModel::edit(std::size_t output) {
  if (target_ == EqTarget::kGroup) return &group_;
  auto* o = at(output);
  return o != nullptr ? &o->eq : nullptr;
}

const EqEdit* EqModel::edit(std::size_t output) const {
  if (target_ == EqTarget::kGroup) return &group_;
  return output < outputs_.size() ? &outputs_[output].eq : nullptr;
}

void EqModel::update(const Json& t, std::int64_t now_ms) {
  const auto settled = [now_ms](const EqEdit& e) {
    return !e.unsent && !e.changed && now_ms >= e.hold_until_ms;
  };
  if (t.contains("group") && t["group"].is_object() && t["group"].contains("eq") &&
      t["group"]["eq"].is_object() && settled(group_)) {
    read_eq(group_, t["group"]["eq"], "bands", "bypass", "preset");
  }
  if (!t.contains("devices") || !t["devices"].is_array()) return;
  std::vector<EqOutput> next;
  for (const auto& d : t["devices"]) {
    if (!d.is_object()) continue;
    const std::string id = text(d, "id", "");
    if (id.empty()) continue;
    const auto old =
        std::find_if(outputs_.begin(), outputs_.end(), [&](const auto& o) { return o.id == id; });
    EqOutput o;
    const bool known = old != outputs_.end();
    if (known) o = *old;
    o.id = id;
    o.name = text(d, "name", "");
    if (!known || (settled(o.eq) && !o.crossover_unsent)) {
      read_eq(o.eq, d, "eq", "eq_bypass", "eq_preset");
      read_crossover(o, d);
    }
    next.push_back(std::move(o));
  }
  outputs_ = std::move(next);
}

void EqModel::touch_bands(EqEdit& e) {
  e.unsent = true;
  e.changed = true;
  const auto* preset = dsp::eq_preset_of(settings_of(e.bands));
  e.preset = preset != nullptr ? std::string(preset->name) : "custom";
}

void EqModel::select_band(std::size_t band, std::size_t output) {
  const auto* e = std::as_const(*this).edit(output);
  if (e != nullptr && band < e->bands.size()) band_ = band;
}

void EqModel::adjust_gain(int steps, std::size_t output) {
  auto* e = edit(output);
  if (e == nullptr || e->bands.empty()) return;
  band_ = std::min(band_, e->bands.size() - 1);
  auto& b = e->bands[band_];
  const double db = std::round((b.gain_db + kGainStepDb * steps) / kGainStepDb) * kGainStepDb;
  b.gain_db = static_cast<float>(std::clamp(db, kMinGainDb, kMaxGainDb));
  touch_bands(*e);
}

void EqModel::on_band_key(std::string_view t, EqEdit& e) {
  if (t == "a") {
    if (e.bands.size() >= dsp::kMaxEqBands) {
      message_ = "an equaliser has at most ten bands";
      return;
    }
    e.bands.push_back(dsp::EqBand{true, dsp::BandType::kPeaking, 1000.0F, 1.0F, 0.0F});
    band_ = e.bands.size() - 1;
    touch_bands(e);
    return;
  }
  if (e.bands.empty()) return;
  band_ = std::min(band_, e.bands.size() - 1);
  auto& b = e.bands[band_];
  const auto scale_q = [&b](double factor) {
    b.q = static_cast<float>(std::clamp(std::round(b.q * factor * 100.0) / 100.0, kMinQ, kMaxQ));
  };
  if (t == "," || t == "<") {
    b.frequency_hz = static_cast<float>(step_hz(b.frequency_hz, t == "<" ? -1.0 / 3.0 : -1.0 / 12.0));
  } else if (t == "." || t == ">") {
    b.frequency_hz = static_cast<float>(step_hz(b.frequency_hz, t == ">" ? 1.0 / 3.0 : 1.0 / 12.0));
  } else if (t == "w") {  // wider
    scale_q(1.0 / 1.25);
  } else if (t == "n") {  // narrower
    scale_q(1.25);
  } else if (t == "t") {
    b.type = static_cast<dsp::BandType>((static_cast<int>(b.type) + 1) % 5);
  } else if (t == "0") {
    b.gain_db = 0.0F;
  } else if (t == "d" || t == "\x1b[3~") {
    e.bands.erase(e.bands.begin() + static_cast<std::ptrdiff_t>(band_));
    band_ = std::min(band_, e.bands.empty() ? 0 : e.bands.size() - 1);
  } else {
    return;
  }
  touch_bands(e);
}

// The crossover and the role belong to the output, whichever equaliser the other keys act on.
void EqModel::on_output_key(std::string_view t, EqOutput& o) {
  constexpr double kStep = 1.0 / 6.0;  // of an octave
  auto& x = o.crossover;
  const dsp::CrossoverSettings before = x;
  if (t == "h") {
    x.high_pass_hz = static_cast<float>(x.high_pass_hz <= 0.0F ? kMinHz : step_hz(x.high_pass_hz, kStep));
  } else if (t == "H") {
    x.high_pass_hz = static_cast<float>(x.high_pass_hz <= kMinHz ? 0.0 : step_hz(x.high_pass_hz, -kStep));
  } else if (t == "l") {
    x.low_pass_hz = static_cast<float>(x.low_pass_hz <= 0.0F ? kMaxHz : step_hz(x.low_pass_hz, -kStep));
  } else if (t == "L") {
    x.low_pass_hz = static_cast<float>(x.low_pass_hz >= kMaxHz ? 0.0 : step_hz(x.low_pass_hz, kStep));
  } else if (t == "x") {
    x.slope_db = x.slope_db == 24 ? std::uint8_t{48} : std::uint8_t{24};
  } else if (t == "r") {
    static constexpr std::array<const char*, 5> kRoles{"full", "left", "right", "centre", "sub"};
    std::size_t next = 0;
    for (std::size_t i = 0; i < kRoles.size(); ++i) {
      if (o.role == kRoles[i]) next = (i + 1) % kRoles.size();
    }
    o.role = kRoles[next];
    // What the daemon will make of it, so the curve does not wait for its report.
    const auto slope = x.slope_db;
    x = dsp::role_settings(*dsp::speaker_role_from_string(o.role), dsp::kDefaultCrossoverHz, false).crossover;
    x.slope_db = slope;
    o.crossover_unsent = false;  // the role replaces a crossover that was still waiting
    o.eq.changed = true;
    immediate_.push_back({"output.set_role", Json{{"id", o.id}, {"role", o.role}}});
    return;
  } else {
    return;
  }
  // The band an output plays cannot be empty: the two corners do not cross.
  if (x.high_pass_hz > 0.0F && x.low_pass_hz > 0.0F && x.high_pass_hz >= x.low_pass_hz) {
    x = before;
    message_ = "the high-pass stays below the low-pass";
    return;
  }
  o.role = "custom";  // the daemon names it again in its next report
  o.crossover_unsent = true;
  o.eq.changed = true;
}

void EqModel::send_edit(std::size_t output, const char* key, const Json& value) {
  auto* e = edit(output);
  if (e == nullptr) return;
  e->changed = true;
  if (target_ == EqTarget::kGroup) {
    immediate_.push_back({"group.set_eq", Json{{key, value}}});
    return;
  }
  const bool whole = std::string_view(key) == "bands";
  const char* method = whole                               ? "output.set_eq"
                       : std::string_view(key) == "preset" ? "output.set_eq_preset"
                                                           : "output.bypass_eq";
  immediate_.push_back({method, Json{{"id", outputs_[output].id}, {key, value}}});
}

void EqModel::cycle_preset(std::size_t output, int step) {
  auto* e = edit(output);
  if (e == nullptr) return;
  const auto presets = dsp::eq_presets();
  const auto count = static_cast<int>(presets.size());
  int at = step > 0 ? -1 : 0;  // from a curve of one's own: forward to the first, back to the last
  for (int i = 0; i < count; ++i) {
    if (presets[static_cast<std::size_t>(i)].name == e->preset) at = i;
  }
  const auto& next = presets[static_cast<std::size_t>(((at + step) % count + count) % count)];
  e->bands = bands_of(next.settings);
  e->preset = std::string(next.name);
  e->unsent = false;  // a preset replaces bands that were still waiting to be sent
  band_ = 0;
  send_edit(output, "preset", e->preset);
}

void EqModel::toggle_bypass(std::size_t output) {
  auto* e = edit(output);
  if (e == nullptr) return;
  e->bypass = !e->bypass;
  e->bypassed_here = e->bypass;
  send_edit(output, "bypass", e->bypass);
}

void EqModel::paste(std::size_t output) {
  auto* e = edit(output);
  if (e == nullptr) return;
  if (!clipboard_) {
    message_ = "nothing copied yet: 'c' copies the equaliser on the screen";
    return;
  }
  e->bands = *clipboard_;
  band_ = 0;
  touch_bands(*e);
  e->unsent = false;
  send_edit(output, "bands", bands_json(e->bands));
}

void EqModel::on_key(std::string_view t, std::size_t output) {
  message_.clear();
  auto* e = edit(output);
  const bool arrow = t.size() >= 3 && t.front() == '\x1b' && t[1] == '[';
  const char last = t.empty() ? '\0' : t.back();
  if (t == "g") {
    target_ = target_ == EqTarget::kGroup ? EqTarget::kOutput : EqTarget::kGroup;
    band_ = 0;
  } else if (arrow && (last == 'C' || last == 'D')) {
    if (e == nullptr || e->bands.empty()) return;
    const std::size_t top = e->bands.size() - 1;
    band_ = last == 'C' ? std::min(band_ + 1, top) : (band_ > 0 ? std::min(band_, top) - 1 : 0);
  } else if (arrow && (last == 'A' || last == 'B')) {
    adjust_gain((last == 'A' ? 1 : -1) * (is_shifted(t) ? kFast : 1), output);
  } else if (t == "p" || t == "P") {
    cycle_preset(output, t == "p" ? 1 : -1);
  } else if (t == " ") {
    toggle_bypass(output);
  } else if (t == "c") {
    if (e == nullptr) return;
    clipboard_ = e->bands;
    message_ = "copied: 'v' gives it to the equaliser on the screen";
  } else if (t == "v") {
    paste(output);
  } else if (t == "h" || t == "H" || t == "l" || t == "L" || t == "x" || t == "r") {
    if (auto* o = at(output)) on_output_key(t, *o);
  } else if (e != nullptr) {
    on_band_key(t, *e);
  }
}

std::vector<TuneRequest> EqModel::take_requests(std::int64_t now_ms) {
  std::vector<TuneRequest> out = std::move(immediate_);
  immediate_.clear();
  const bool due = now_ms - last_send_ms_ >= kSendEveryMs;
  const auto settle = [&](EqEdit& e, bool waiting) {
    if (e.changed) e.hold_until_ms = now_ms + kHoldMs;
    e.changed = waiting && !due;
  };
  for (auto& o : outputs_) {
    settle(o.eq, o.eq.unsent || o.crossover_unsent);
    if (!due) continue;
    if (o.eq.unsent) out.push_back({"output.set_eq", Json{{"id", o.id}, {"bands", bands_json(o.eq.bands)}}});
    if (o.crossover_unsent) {
      out.push_back({"output.set_crossover", Json{{"id", o.id},
                                                  {"high_pass_hz", std::round(o.crossover.high_pass_hz)},
                                                  {"low_pass_hz", std::round(o.crossover.low_pass_hz)},
                                                  {"slope_db", o.crossover.slope_db}}});
    }
    if (o.eq.unsent || o.crossover_unsent) last_send_ms_ = now_ms;
    o.eq.unsent = false;
    o.crossover_unsent = false;
  }
  settle(group_, group_.unsent);
  if (due && group_.unsent) {
    out.push_back({"group.set_eq", Json{{"bands", bands_json(group_.bands)}}});
    group_.unsent = false;
    last_send_ms_ = now_ms;
  }
  return out;
}

void EqModel::on_reply(const TuneRequest& request, const std::string& error, std::int64_t now_ms) {
  if (error.empty()) return;
  // Refused: show what the daemon really has again, from the next telemetry frame on.
  if (request.method == "group.set_eq") {
    group_.hold_until_ms = now_ms;
    group_.bypassed_here = false;
    return;
  }
  const std::string id = request.params.value("id", std::string());
  for (auto& o : outputs_) {
    if (o.id != id) continue;
    o.eq.hold_until_ms = now_ms;
    o.eq.bypassed_here = false;
  }
}

std::vector<TuneRequest> EqModel::closing_requests() const {
  std::vector<TuneRequest> out;
  for (const auto& o : outputs_) {
    if (o.eq.bypass && o.eq.bypassed_here)
      out.push_back({"output.bypass_eq", Json{{"id", o.id}, {"bypass", false}}});
  }
  if (group_.bypass && group_.bypassed_here) out.push_back({"group.set_eq", Json{{"bypass", false}}});
  return out;
}

std::vector<double> EqModel::response_db(std::size_t output, std::span<const double> hz) const {
  dsp::ChainParams p;
  if (output < outputs_.size()) {
    const auto& o = outputs_[output];
    p.eq = settings_of(o.eq.bands);
    p.eq_bypass = o.eq.bypass;
    p.crossover = o.crossover;
  }
  p.group_eq = settings_of(group_.bands);
  p.group_eq_bypass = group_.bypass;
  std::vector<double> db(hz.size());
  dsp::chain_response_db(p, kRate, hz, db);
  return db;
}

}  // namespace huysync::ctl
