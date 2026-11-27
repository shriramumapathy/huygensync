#include "huysync/ownership/ownership_coordinator.hpp"

#include <algorithm>
#include <string_view>

namespace huysync::ownership {

namespace {
constexpr std::string_view kJackProblem = "the jack of sound card ";
}  // namespace

OwnershipCoordinator::OwnershipCoordinator(TakeoverPlatform& platform, config::Store& state)
    : platform_(platform), journal_(state) {}

Status OwnershipCoordinator::ensure_loaded() {
  if (loaded_) return {};
  if (auto s = journal_.load(); !s) {
    return Error{
        s.error().code,
        "cannot read the takeover record (" + s.error().message +
            "); if the desktop's audio is not back to normal, see \"Restoring by hand\" in the README"};
  }
  loaded_ = true;
  return {};
}

Result<bool> OwnershipCoordinator::has_record() {
  const std::lock_guard lock(work_mutex_);
  if (auto s = ensure_loaded(); !s) return s.error();
  return !journal_.empty();
}

void OwnershipCoordinator::publish(std::vector<std::string> problems) {
  device::OwnershipStatus st;
  st.state = owned_ && !journal_.empty() ? device::OwnershipState::kOwned : device::OwnershipState::kReleased;
  for (const auto& a : journal_.actions()) {
    // One line per thing held: the two speaker entries describe the same speaker.
    if (a.kind != ActionKind::kRememberSpeaker) st.held.push_back(describe(a));
  }
  st.problems = std::move(problems);
  st.jack_route = route_;
  st.headphones = headphones_;
  const std::lock_guard lock(status_mutex_);
  status_ = std::move(st);
}

device::OwnershipStatus OwnershipCoordinator::status() {
  const std::lock_guard lock(status_mutex_);
  return status_;
}

Status OwnershipCoordinator::step(const Action& action) {
  if (auto s = journal_.push(action); !s) return s;
  auto applied = platform_.apply(action);
  if (applied) return {};
  // The action may have been made in part. Its record goes only once it has been undone.
  if (platform_.undo(action)) (void)journal_.erase(journal_.actions().size() - 1);
  return applied;
}

Status OwnershipCoordinator::release_locked(std::vector<std::string>& problems) {
  bool failed = false;
  for (std::size_t i = journal_.actions().size(); i-- > 0;) {
    const Action action = journal_.actions()[i];
    if (auto s = platform_.undo(action); !s) {
      if (action.kind == ActionKind::kRememberSpeaker) {
        // A speaker that is switched off or out of range cannot be reconnected, now or by a later try, and
        // nothing of the desktop's is left changed by that. Kept on record it would fail every release and
        // so block every later takeover (seen on real hardware, 2026-11-14).
        problems.push_back("speaker " + action.target + " did not reconnect to the desktop (" +
                           s.error().message + "); connect it again when it is on");
        (void)journal_.erase(i);
        continue;
      }
      failed = true;
      problems.push_back("could not give back " + describe(action) + ": " + s.error().message);
      continue;  // stays recorded: the next release() tries again
    }
    if (auto s = journal_.erase(i); !s) {
      problems.push_back("could not update the takeover record: " + s.error().message);
    }
  }
  owned_ = false;
  if (failed) return Error{ErrorCode::kIo, "some audio devices could not be given back"};
  return {};
}

Status OwnershipCoordinator::take_over() {
  const std::lock_guard lock(work_mutex_);
  if (auto s = ensure_loaded(); !s) return s;
  if (owned_) return {};
  std::vector<std::string> problems;
  std::size_t leftover = 0;  // mixer records an earlier process left that could not be undone yet
  if (!journal_.empty()) {
    // A record this object did not make: an earlier process was killed. Restore before starting again.
    std::vector<std::string> release_problems;
    if (auto s = release_locked(release_problems); !s) {
      // Only mixers left: the desktop plays on the card again, and some controls cannot change while it
      // does (an HDA codec's "Independent HP"). Take the card first, then put them back, below.
      const auto& left = journal_.actions();
      if (!std::all_of(left.begin(), left.end(),
                       [](const Action& a) { return a.kind == ActionKind::kPrepareMixer; })) {
        publish(std::move(release_problems));
        return s;
      }
      leftover = left.size();
    } else {
      problems = std::move(release_problems);
    }
  }
  auto survey = platform_.survey();
  if (!survey) {
    publish({survey.error().message});
    return survey.error();
  }
  owned_ = true;
  headphones_ = survey->headphones;

  std::vector<std::string> reserved;
  for (const auto& card : survey->cards) {
    const Action a{ActionKind::kReserveCard, card};
    if (!is_valid_action(a)) continue;
    if (auto s = step(a); !s) {
      problems.push_back("sound card " + card + " was not taken over: " + s.error().message);
    } else {
      reserved.push_back(card);
    }
  }

  // Windows: the desktop's sound goes to a spare output, which HuygenSync captures and plays on the group.
  if (!survey->redirect_problem.empty()) problems.push_back(survey->redirect_problem);
  if (survey->default_output) {
    const Action a{ActionKind::kRedirectDefaultOutput, survey->default_output->second,
                   survey->default_output->first};
    if (is_valid_action(a)) {
      if (auto s = step(a); !s)
        problems.push_back("the desktop's sound was not routed through HuygenSync: " + s.error().message);
    }
  }

  if (!survey->manages_bluetooth) {
    // Bluetooth stays with the system (Windows): nothing to take over.
  } else if (!survey->bluetooth_problem.empty()) {
    problems.push_back(survey->bluetooth_problem);
  } else {
    std::vector<Action> group;
    for (const auto& address : survey->speakers) {
      if (is_valid_action({ActionKind::kRememberSpeaker, address})) {
        group.push_back({ActionKind::kRememberSpeaker, address});
      }
    }
    const std::size_t speakers = group.size();
    group.push_back({ActionKind::kDisableSessionBluetooth, {}});
    if (!survey->bluetooth_audio_running) group.push_back({ActionKind::kStartBluetoothAudio, {}});
    const std::size_t first = journal_.actions().size();
    bool ok = true;
    for (const auto& a : group) {
      if (auto s = step(a); !s) {
        problems.push_back("Bluetooth speakers were not taken over: " + s.error().message);
        ok = false;
        break;
      }
    }
    if (ok) {
      for (std::size_t i = 0; i < speakers; ++i) {
        const Action a{ActionKind::kAttachSpeaker, group[i].target};
        if (auto s = step(a); !s) {
          problems.push_back("speaker " + a.target + " did not reconnect (" + s.error().message +
                             "); connect it again");
        }
      }
    } else {
      // Bluetooth is all or nothing: put back the steps already made, newest first.
      for (std::size_t i = journal_.actions().size(); i-- > first;) {
        const Action a = journal_.actions()[i];
        if (auto s = platform_.undo(a); !s) {
          problems.push_back("could not give back " + describe(a) + ": " + s.error().message);
          continue;
        }
        (void)journal_.erase(i);
      }
    }
  }
  // The cards are ours now, so the desktop has stopped playing on them: put back what the earlier
  // process left changed, then read those mixers again so the new record holds the desktop's settings.
  std::vector<std::string> stuck;  // their old record stays and still holds the desktop's settings
  if (leftover > 0) {
    for (std::size_t i = leftover; i-- > 0;) {
      const Action a = journal_.actions()[i];
      if (auto s = platform_.undo(a); !s) {
        problems.push_back("could not give back " + describe(a) + ": " + s.error().message);
        stuck.push_back(a.target);
      } else {
        (void)journal_.erase(i);
      }
    }
    if (auto again = platform_.survey()) survey->mixers = std::move(again->mixers);
  }
  // Last, once the desktop has let go of everything and settled: the mixers of the cards we hold.
  for (const auto& [card, found] : survey->mixers) {
    if (std::find(reserved.begin(), reserved.end(), card) == reserved.end()) continue;
    if (std::find(stuck.begin(), stuck.end(), card) != stuck.end()) continue;
    const Action a{ActionKind::kPrepareMixer, card, found};
    if (!is_valid_action(a)) continue;
    if (auto s = step(a); !s) {
      problems.push_back("the mixer of sound card " + card + " was not set (" + s.error().message +
                         "); its outputs may be muted");
    }
  }
  (void)route_jacks(problems);
  if (journal_.empty()) owned_ = false;  // nothing was taken: a later take_over() tries again
  publish(std::move(problems));
  return {};
}

Status OwnershipCoordinator::route_jacks(std::vector<std::string>& problems) {
  Status first;
  if (!owned_) return first;
  for (const auto& a : journal_.actions()) {
    if (a.kind != ActionKind::kPrepareMixer) continue;
    if (auto s = platform_.route_jack(a.target, route_); !s) {
      problems.push_back(std::string(kJackProblem) + a.target + " was not switched to " +
                         std::string(device::to_string(route_)) + " (" + s.error().message + ")");
      if (first) first = s;
    }
  }
  return first;
}

Status OwnershipCoordinator::set_jack_route(device::JackRoute route) {
  const std::lock_guard lock(work_mutex_);
  route_ = route;
  // What the takeover reported stays; only what an earlier switch reported is replaced.
  std::vector<std::string> problems;
  for (auto& p : status().problems) {
    if (!p.starts_with(kJackProblem)) problems.push_back(std::move(p));
  }
  auto s = route_jacks(problems);
  publish(std::move(problems));
  return s;
}

Status OwnershipCoordinator::release() {
  const std::lock_guard lock(work_mutex_);
  if (auto s = ensure_loaded(); !s) return s;
  std::vector<std::string> problems;
  auto s = release_locked(problems);
  publish(std::move(problems));
  return s;
}

}  // namespace huysync::ownership
