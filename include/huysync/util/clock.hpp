// Clock and Waiter: the only way any code reads time or waits for it.
// Contract: Clock::now() is monotonic. A Waiter created by a clock sleeps until notified or until that
// clock reaches a deadline; with a FakeClock that means virtual time, so tests never depend on real time.
// Thread-safety: now() may be called from any thread. A Waiter may be notified from any thread but waited
// on by one thread at a time. Real-time safety: now() is real-time safe. Waiter::notify() takes a lock and
// must not be called from a real-time thread; real-time threads only wait on devices.
#pragma once

#include <memory>

#include "huysync/util/types.hpp"

namespace huysync::util {

class Waiter {
 public:
  virtual ~Waiter() = default;
  // Wakes the waiting thread, or makes the next wait return immediately. Notifications do not queue up.
  virtual void notify() noexcept = 0;
  // Blocks until notified (returns true, consuming the notification) or until the owning clock reaches
  // `deadline` (returns false).
  virtual bool wait_until(TimePoint deadline) = 0;
};

class Clock {
 public:
  virtual ~Clock() = default;
  [[nodiscard]] virtual TimePoint now() const noexcept = 0;
  [[nodiscard]] virtual std::unique_ptr<Waiter> make_waiter() = 0;
};

}  // namespace huysync::util
