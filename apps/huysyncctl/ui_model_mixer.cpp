// UiModel, the part behind the Mixer screen: its keys and what they change.
#include <algorithm>
#include <cmath>

#include "ui_model.hpp"

namespace huysync::ctl {
namespace {

using api::Json;

double round_to(double v, double unit) { return std::round(v / unit) * unit; }

}  // namespace

void UiModel::on_mixer_key(std::string_view t) {
  const bool shift = t.size() > 3 && t.find(";2") != std::string_view::npos;
  const char last = t.empty() ? '\0' : t.back();
  const bool arrow = t.size() >= 3 && t.front() == '\x1b';
  if (arrow ? last == 'A' : t == "k") {
    if (selected_ > 0) select(selected_ - 1);
  } else if (arrow ? last == 'B' : t == "j") {
    select(selected_ + 1);
  } else if (arrow ? last == 'C' : (t == "l" || t == "+" || t == "=")) {
    adjust(shift ? kFast : 1);
  } else if (arrow ? last == 'D' : (t == "h" || t == "-")) {
    adjust(shift ? -kFast : -1);
  } else if (t == "L") {
    adjust(kFast);
  } else if (t == "H" || t == "_") {
    adjust(-kFast);
  } else if (t == "v") {
    focus(MixControl::kVolume);
  } else if (t == "b") {
    focus(MixControl::kBalance);
  } else if (t == "x") {
    // Repeated: through the four cells of the matrix.
    const int c = static_cast<int>(control_);
    const int first = static_cast<int>(MixControl::kLL);
    focus(static_cast<MixControl>(c < first || c == static_cast<int>(MixControl::kRR) ? first : c + 1));
  } else if (t == "m") {
    toggle_mute();
  } else if (t == "s") {
    toggle_solo();
  } else if (t == "i") {
    toggle_polarity();
  } else if (t == "r") {
    if (auto* o = current()) cycle_route(*o);
  } else if (t == "0") {
    if (auto* o = current()) reset_control(*o);
  }
}

void UiModel::adjust_control(UiOutput& o, int steps) {
  message_.clear();
  if (control_ == MixControl::kVolume) {
    o.gain = step_gain(o.gain, steps);
    o.unsent |= kVolumeBit;
  } else if (control_ == MixControl::kBalance) {
    o.balance = std::clamp(round_to(o.balance + kMixStep * steps, kMixStep), -1.0, 1.0);
    o.unsent |= kBalanceBit;
  } else {
    auto& cell = o.matrix[static_cast<std::size_t>(control_) - static_cast<std::size_t>(MixControl::kLL)];
    cell = std::clamp(round_to(cell + kMixStep * steps, kMixStep), -1.0, 1.0);
    o.route = "custom";  // the daemon names it again in its next report
    o.unsent |= kMatrixBit;
  }
  o.changed = true;
}

void UiModel::reset_control(UiOutput& o) {
  if (control_ == MixControl::kVolume) {
    o.gain = 1.0;
    o.unsent |= kVolumeBit;
  } else if (control_ == MixControl::kBalance) {
    o.balance = 0.0;
    o.unsent |= kBalanceBit;
  } else {
    const bool straight = control_ == MixControl::kLL || control_ == MixControl::kRR;
    o.matrix[static_cast<std::size_t>(control_) - static_cast<std::size_t>(MixControl::kLL)] =
        straight ? 1.0 : 0.0;
    o.unsent |= kMatrixBit;
  }
  o.changed = true;
}

void UiModel::send_now(UiOutput& o, const char* method, const char* key, const Json& value) {
  immediate_.push_back({method, Json{{"id", o.id}, {key, value}}});
  o.changed = true;
}

void UiModel::toggle_mute() {
  auto* o = current();
  if (o == nullptr) return;
  o->muted = !o->muted;
  send_now(*o, "output.mute", "muted", o->muted);
}

void UiModel::toggle_solo() {
  auto* o = current();
  if (o == nullptr) return;
  o->solo = !o->solo;
  o->soloed_here = o->solo;
  send_now(*o, "output.solo", "solo", o->solo);
}

void UiModel::toggle_polarity() {
  auto* o = current();
  if (o == nullptr) return;
  o->inverted = !o->inverted;
  send_now(*o, "output.set_polarity", "inverted", o->inverted);
}

void UiModel::cycle_route(UiOutput& o) {
  static constexpr std::array<const char*, 4> kOrder{"stereo", "mono", "left", "right"};
  std::size_t next = 0;
  for (std::size_t i = 0; i < kOrder.size(); ++i) {
    if (o.route == kOrder[i]) next = (i + 1) % kOrder.size();
  }
  o.route = kOrder[next];
  static constexpr std::array<std::array<double, 4>, 4> kCells{
      {{1.0, 0.0, 0.0, 1.0}, {0.5, 0.5, 0.5, 0.5}, {1.0, 0.0, 1.0, 0.0}, {0.0, 1.0, 0.0, 1.0}}};
  o.matrix = kCells[next];
  o.unsent &= ~kMatrixBit;  // a preset replaces a matrix that was still waiting to be sent
  send_now(o, "output.set_route", "route", o.route);
}

}  // namespace huysync::ctl
