// FakeClock: virtual time that moves only when a test (or a simulation driver) advances it.
// Contract: now() returns the last value set; advance() wakes every waiter whose deadline has passed.
// Thread-safety: all members may be called from any thread. now() is real-time safe (one atomic load).
#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "huysync/util/clock.hpp"

namespace huysync::util {

class FakeWaiter;

class FakeClock final : public Clock {
 public:
  explicit FakeClock(TimePoint start = TimePoint{Duration{1'000'000'000}}) noexcept;
  ~FakeClock() override;
  FakeClock(const FakeClock&) = delete;
  FakeClock& operator=(const FakeClock&) = delete;

  [[nodiscard]] TimePoint now() const noexcept override;
  [[nodiscard]] std::unique_ptr<Waiter> make_waiter() override;

  void advance(Duration d);
  void set(TimePoint t);

 private:
  friend class FakeWaiter;
  void wake_all();
  void unregister(FakeWaiter* w);

  std::atomic<std::int64_t> now_ns_;
  std::mutex mutex_;
  std::vector<FakeWaiter*> waiters_;
};

}  // namespace huysync::util
