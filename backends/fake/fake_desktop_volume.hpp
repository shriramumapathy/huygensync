// FakeDesktopVolume: the desktop's volume for the HuygenSync sink, simulated. desktop_sets() is the user
// pressing a volume key; shown() is what the desktop's slider shows. Echoes of set() go through the same
// VolumeEcho as the real backend, delivered when the test says (echo_all()), as a real desktop does late.
// Thread-safety: callable from any thread; the callback runs on the caller's.
#pragma once

#include <functional>
#include <mutex>
#include <vector>

#include "huysync/source/desktop_volume.hpp"

namespace huysync::backends::fake {

class FakeDesktopVolume final : public source::DesktopVolume {
 public:
  void set(double gain) override {
    const std::lock_guard l(mutex_);
    shown_ = gain;
    echo_.sent(gain);
    echoes_.push_back(gain);
  }
  void on_change(std::function<void(double)> callback) override {
    const std::lock_guard l(mutex_);
    callback_ = std::move(callback);
  }
  // The desktop announces each value set() gave it, in order.
  void echo_all() {
    const std::lock_guard l(mutex_);
    for (double g : echoes_) hear(g);
    echoes_.clear();
  }
  // The user pressed a volume key (or muted: 0).
  void desktop_sets(double gain) {
    const std::lock_guard l(mutex_);
    shown_ = gain;
    hear(gain);
  }
  double shown() {
    const std::lock_guard l(mutex_);
    return shown_;
  }

 private:
  void hear(double g) {
    if (const auto users = echo_.heard(g); users && callback_) callback_(*users);
  }
  std::mutex mutex_;
  std::function<void(double)> callback_;
  source::VolumeEcho echo_;
  std::vector<double> echoes_;
  double shown_ = 1.0;
};

}  // namespace huysync::backends::fake
