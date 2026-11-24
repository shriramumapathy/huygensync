// DesktopVolume: the desktop's own volume for HuygenSync's output (on Linux the "HuygenSync" sink): what
// its volume keys, its sound settings and its tray set. The daemon keeps it and the group volume equal, so
// the keyboard's volume keys turn the whole group up and down.
// Contract:
//   - set() makes the desktop show `gain` (linear, unmuted). The change that causes is not reported back.
//     While no sink exists the value is kept and given to the next one when it appears.
//   - on_change() reports a change the desktop made, as a linear gain (0 while muted), from the backend's
//     own thread. One subscriber; a later call replaces it; an empty function stops it, and once that call
//     returns the old function is never called again.
// Thread-safety: every method from any thread. Not real-time safe.
//
// VolumeEcho is the part of that contract that is logic rather than an OS call: setting the desktop's
// volume makes the desktop announce it, and those announcements arrive late, after the next set() perhaps.
// Reporting them would drag the group back to where a dragged slider was a moment ago.
#pragma once

#include <cmath>
#include <cstddef>
#include <deque>
#include <functional>
#include <optional>

namespace huysync::source {

class DesktopVolume {
 public:
  virtual ~DesktopVolume() = default;
  virtual void set(double gain) = 0;
  virtual void on_change(std::function<void(double gain)> callback) = 0;
};

// Tells the desktop's own changes from the echoes of ours. Thread-safety: none; the owner locks.
class VolumeEcho {
 public:
  static constexpr double kSame = 1e-3;  // the desktop rounds what it is given
  static constexpr std::size_t kMaxPending = 64;
  // A new sink announces its starting value (and perhaps a restored one) before ours: that many are
  // ignored at most, so a sink that never shows ours still follows the user afterwards.
  static constexpr int kStartingValues = 4;

  // We asked the desktop for `gain`.
  void sent(double gain) {
    if (pending_.size() >= kMaxPending) pending_.pop_front();
    pending_.push_back(gain);
  }
  // A sink appeared and was sent what the group has: until it shows that, what it says is not the user's.
  void new_sink(double gain) {
    pending_.clear();
    sent(gain);
    starting_ = kStartingValues;
  }
  // The desktop says the volume is `gain`. Returns it if that is the user's change, nothing if it is ours.
  std::optional<double> heard(double gain) {
    for (std::size_t i = 0; i < pending_.size(); ++i) {
      if (std::abs(pending_[i] - gain) <= kSame) {
        // Echoes come in order; any before this one were skipped by the desktop.
        pending_.erase(pending_.begin(), pending_.begin() + static_cast<std::ptrdiff_t>(i) + 1);
        starting_ = 0;
        return std::nullopt;
      }
    }
    if (starting_ > 0) {
      --starting_;
      return std::nullopt;
    }
    pending_.clear();
    return gain;
  }

 private:
  std::deque<double> pending_;
  int starting_ = 0;
};

}  // namespace huysync::source
