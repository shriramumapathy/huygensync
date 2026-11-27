#include "fake/fake_takeover.hpp"

#include <algorithm>

namespace huysync::backends::fake {

using ownership::Action;
using ownership::ActionKind;

FakeTakeoverPlatform::FakeTakeoverPlatform() {
  state_.cards = {{"0", Holder::kDesktop}, {"1", Holder::kDesktop}};
  state_.speakers = {{"AA:BB:CC:DD:EE:01", Holder::kDesktop}, {"AA:BB:CC:DD:EE:02", Holder::kDesktop}};
  state_.mixers = {{"0", "Master=off"}};
}

Result<ownership::Survey> FakeTakeoverPlatform::survey() {
  if (!survey_failure_.empty()) return Error{ErrorCode::kUnavailable, survey_failure_};
  ownership::Survey s;
  for (const auto& [card, holder] : state_.cards) s.cards.push_back(card);
  for (const auto& [address, holder] : state_.speakers) {
    if (holder != Holder::kNobody) s.speakers.push_back(address);
  }
  for (const auto& [card, settings] : state_.mixers) s.mixers.emplace_back(card, settings);
  if (!state_.service_installed) s.bluetooth_problem = "the Bluetooth audio service is not installed";
  s.bluetooth_audio_running = state_.service_running;
  s.headphones = state_.headphones;
  if (!state_.spare_output.empty() && !state_.default_output.empty() &&
      state_.spare_output != state_.default_output)
    s.default_output = std::make_pair(state_.default_output, state_.spare_output);
  s.manages_bluetooth = state_.manages_bluetooth;
  s.redirect_problem = state_.redirect_problem;
  return s;
}

void FakeTakeoverPlatform::fail_apply(ActionKind kind, std::string message, int times) {
  apply_failures_[kind] = {std::move(message), times};
}

void FakeTakeoverPlatform::fail_undo(ActionKind kind, std::string message, int times) {
  undo_failures_[kind] = {std::move(message), times};
}

void FakeTakeoverPlatform::kill_at(int n, KillPoint point) {
  kill_in_ = n;
  kill_point_ = point;
}

void FakeTakeoverPlatform::process_died() {
  for (auto& [card, holder] : state_.cards) {
    if (holder == Holder::kDaemon) holder = Holder::kDesktop;
  }
}

void FakeTakeoverPlatform::drop_speakers(Holder from) {
  for (auto& [address, holder] : state_.speakers) {
    if (holder == from) holder = Holder::kNobody;
  }
}

void FakeTakeoverPlatform::reconnect(const std::string& address) {
  const auto it = state_.speakers.find(address);
  if (it == state_.speakers.end()) return;
  it->second = state_.session_bluetooth ? Holder::kDesktop
               : state_.service_running ? Holder::kDaemon
                                        : Holder::kNobody;
}

void FakeTakeoverPlatform::effect(const Action& a) {
  switch (a.kind) {
    case ActionKind::kReserveCard:
      state_.cards[a.target] = Holder::kDaemon;
      break;
    case ActionKind::kRememberSpeaker:
      break;
    case ActionKind::kDisableSessionBluetooth:
      state_.config = ConfigFile::kOurs;
      state_.session_bluetooth = false;  // the session manager restarts and reads the file
      drop_speakers(Holder::kDesktop);
      break;
    case ActionKind::kStartBluetoothAudio:
      state_.service_running = true;
      break;
    case ActionKind::kAttachSpeaker:
      reconnect(a.target);
      break;
    case ActionKind::kPrepareMixer:
      state_.mixers[a.target] = kPreparedMixer;
      break;
    case ActionKind::kRedirectDefaultOutput:
      state_.default_output = a.target;
      break;
  }
}

Status FakeTakeoverPlatform::apply(const Action& a) {
  log_.push_back("apply " + std::string(to_string(a.kind)) + (a.target.empty() ? "" : " " + a.target));
  ++applies_;
  const bool kill = kill_in_ == 0;
  if (kill_in_ >= 0) --kill_in_;
  if (kill && kill_point_ == KillPoint::kBeforeEffect) throw SimulatedKill{};
  if (auto f = apply_failures_.find(a.kind); f != apply_failures_.end() && f->second.second > 0) {
    --f->second.second;
    return Error{ErrorCode::kIo, f->second.first};
  }
  if (a.kind == ActionKind::kReserveCard && !state_.cards.contains(a.target)) {
    return Error{ErrorCode::kNotFound, "no such card"};
  }
  if (a.kind == ActionKind::kPrepareMixer && !state_.mixers.contains(a.target)) {
    return Error{ErrorCode::kNotFound, "the card has no mixer"};
  }
  if (a.kind == ActionKind::kDisableSessionBluetooth && state_.config == ConfigFile::kForeign) {
    return Error{ErrorCode::kAlreadyExists,
                 "a configuration file of that name exists that HuygenSync did not write"};
  }
  effect(a);
  if (kill) throw SimulatedKill{};
  return {};
}

Status FakeTakeoverPlatform::undo(const Action& a) {
  log_.push_back("undo " + std::string(to_string(a.kind)) + (a.target.empty() ? "" : " " + a.target));
  if (auto f = undo_failures_.find(a.kind); f != undo_failures_.end() && f->second.second > 0) {
    --f->second.second;
    return Error{ErrorCode::kIo, f->second.first};
  }
  switch (a.kind) {
    case ActionKind::kReserveCard:
      if (auto it = state_.cards.find(a.target); it != state_.cards.end() && it->second == Holder::kDaemon) {
        it->second = Holder::kDesktop;
      }
      break;
    case ActionKind::kRememberSpeaker:
      reconnect(a.target);
      break;
    case ActionKind::kDisableSessionBluetooth:
      // Only our own file is removed, and only then does the session manager take Bluetooth back; with
      // somebody else's file in place nothing was changed, so nothing changes now.
      if (state_.config == ConfigFile::kOurs) {
        state_.config = ConfigFile::kAbsent;
        state_.session_bluetooth = true;
      }
      break;
    case ActionKind::kStartBluetoothAudio:
      state_.service_running = false;
      drop_speakers(Holder::kDaemon);
      break;
    case ActionKind::kAttachSpeaker:
      break;
    case ActionKind::kPrepareMixer:
      if (const auto& b = state_.busy_while_desktop_plays;
          std::find(b.begin(), b.end(), a.target) != b.end() && state_.cards[a.target] == Holder::kDesktop) {
        return Error{ErrorCode::kIo,
                     "cannot set the mixer control \"Independent HP\": Device or resource busy"};
      }
      // Puts back what was recorded, whether or not apply() got as far as changing it.
      if (auto it = state_.mixers.find(a.target); it != state_.mixers.end()) it->second = a.detail;
      state_.jacks.erase(a.target);
      break;
    case ActionKind::kRedirectDefaultOutput:
      // Back to what was the default, only if the default is still ours to move back (someone may have
      // chosen another since): undo never overrides a choice made after the takeover.
      if (state_.default_output == a.target) state_.default_output = a.detail;
      break;
  }
  return {};
}

Status FakeTakeoverPlatform::route_jack(const std::string& card, device::JackRoute route) {
  if (!route_failure_.empty()) return Error{ErrorCode::kIo, route_failure_};
  const auto it = state_.mixers.find(card);
  if (it == state_.mixers.end() || it->second != kPreparedMixer) {
    return Error{ErrorCode::kInvalidArgument, "the card's mixer is not prepared"};
  }
  state_.jacks[card] = route;
  return {};
}

}  // namespace huysync::backends::fake
