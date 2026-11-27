// FakeTakeoverPlatform: a simulated desktop for ownership tests. It models who holds each sound card and
// each Bluetooth speaker, whether the desktop's session manager handles Bluetooth audio, the takeover
// configuration file, the Bluetooth audio service and each card's mixer settings, and it can fail or "kill
// the process" at any action. A speaker attaches to whoever handles Bluetooth audio at the moment it
// (re)connects, and loses its holder when that side stops handling Bluetooth, as real speakers do.
// Thread-safety: none; tests drive it from one thread.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "huysync/ownership/takeover_platform.hpp"

namespace huysync::backends::fake {

// Thrown by apply() to simulate the process being killed at that point. Tests catch it, drop the
// coordinator without releasing, and call process_died().
struct SimulatedKill {};

// What a card's mixer reads once the daemon has prepared it.
inline constexpr const char* kPreparedMixer = "Master=on";

class FakeTakeoverPlatform final : public ownership::TakeoverPlatform {
 public:
  enum class Holder : std::uint8_t { kNobody, kDesktop, kDaemon };
  enum class ConfigFile : std::uint8_t { kAbsent, kOurs, kForeign };
  struct State {
    std::map<std::string, Holder> cards;
    std::map<std::string, Holder> speakers;
    std::map<std::string, std::string> mixers;       // card -> its mixer settings, as text
    std::map<std::string, device::JackRoute> jacks;  // card -> route, while its mixer is prepared
    std::vector<device::HeadphoneCard> headphones;   // what the survey says each card's jack can do
    bool session_bluetooth = true;                   // the session manager handles Bluetooth audio
    ConfigFile config = ConfigFile::kAbsent;
    bool service_installed = true;
    bool service_running = false;
    // Cards whose mixer cannot be put back while the desktop plays on them (an HDA codec refuses to
    // change "Independent HP" while a stream is open). Only the daemon holding the card frees them.
    std::vector<std::string> busy_while_desktop_plays;
    // A Windows-like desktop: the default output, and a spare one the survey offers to move it to. Both
    // empty (the default): a Linux-like desktop with no redirect.
    std::string default_output;
    std::string spare_output;
    std::string redirect_problem;  // what the survey says when there is no spare
    bool manages_bluetooth = true;
    friend bool operator==(const State&, const State&) = default;
  };
  enum class KillPoint : std::uint8_t { kBeforeEffect, kAfterEffect };

  FakeTakeoverPlatform();  // two cards (card 0 with a mixer) and two speakers, all held by the desktop

  Result<ownership::Survey> survey() override;
  Status apply(const ownership::Action& action) override;
  Status undo(const ownership::Action& action) override;
  // Only a card whose mixer is prepared can be switched. Not in log(), which records actions.
  Status route_jack(const std::string& card, device::JackRoute route) override;
  void fail_route(std::string message) { route_failure_ = std::move(message); }

  State& state() noexcept { return state_; }
  // The next `times` apply()/undo() calls of this kind fail and change nothing.
  void fail_apply(ownership::ActionKind kind, std::string message, int times = 1);
  void fail_undo(ownership::ActionKind kind, std::string message, int times = 1);
  void fail_survey(std::string message) { survey_failure_ = std::move(message); }
  // The n-th apply() from now (0 = the next) throws SimulatedKill, before or after taking effect.
  void kill_at(int n, KillPoint point);
  // What the system does by itself when the daemon's process is gone: its card reservations vanish.
  void process_died();
  // Every call, in order: "apply reserve_card 0", "undo start_bluetooth_audio".
  [[nodiscard]] const std::vector<std::string>& log() const noexcept { return log_; }
  [[nodiscard]] int apply_count() const noexcept { return applies_; }

 private:
  void effect(const ownership::Action& action);
  void reconnect(const std::string& address);
  void drop_speakers(Holder from);

  State state_;
  std::map<ownership::ActionKind, std::pair<std::string, int>> apply_failures_;
  std::map<ownership::ActionKind, std::pair<std::string, int>> undo_failures_;
  std::string survey_failure_;
  std::string route_failure_;
  int kill_in_ = -1;
  KillPoint kill_point_ = KillPoint::kBeforeEffect;
  int applies_ = 0;
  std::vector<std::string> log_;
};

}  // namespace huysync::backends::fake
