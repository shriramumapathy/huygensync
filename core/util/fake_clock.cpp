#include "huysync/util/fake_clock.hpp"

#include <algorithm>
#include <condition_variable>

namespace huysync::util {

class FakeWaiter final : public Waiter {
 public:
  explicit FakeWaiter(FakeClock& clock) : clock_(clock) {}
  ~FakeWaiter() override { clock_.unregister(this); }
  FakeWaiter(const FakeWaiter&) = delete;
  FakeWaiter& operator=(const FakeWaiter&) = delete;

  void notify() noexcept override {
    {
      const std::lock_guard lock(mutex_);
      notified_ = true;
    }
    cv_.notify_all();
  }

  bool wait_until(TimePoint deadline) override {
    std::unique_lock lock(mutex_);
    cv_.wait(lock, [&] { return notified_ || clock_.now() >= deadline; });
    const bool woke = notified_;
    notified_ = false;
    return woke;
  }

  // Called by the clock after time moved; the waiter re-checks its deadline.
  void time_moved() {
    {
      const std::lock_guard lock(mutex_);
    }
    cv_.notify_all();
  }

 private:
  FakeClock& clock_;
  std::mutex mutex_;
  std::condition_variable cv_;
  bool notified_ = false;
};

FakeClock::FakeClock(TimePoint start) noexcept : now_ns_(start.time_since_epoch().count()) {}

FakeClock::~FakeClock() = default;

TimePoint FakeClock::now() const noexcept {
  return TimePoint{Duration{now_ns_.load(std::memory_order_acquire)}};
}

std::unique_ptr<Waiter> FakeClock::make_waiter() {
  auto w = std::make_unique<FakeWaiter>(*this);
  const std::lock_guard lock(mutex_);
  waiters_.push_back(w.get());
  return w;
}

void FakeClock::advance(Duration d) {
  now_ns_.fetch_add(d.count(), std::memory_order_acq_rel);
  wake_all();
}

void FakeClock::set(TimePoint t) {
  now_ns_.store(t.time_since_epoch().count(), std::memory_order_release);
  wake_all();
}

void FakeClock::wake_all() {
  const std::lock_guard lock(mutex_);
  for (FakeWaiter* w : waiters_) w->time_moved();
}

void FakeClock::unregister(FakeWaiter* w) {
  const std::lock_guard lock(mutex_);
  waiters_.erase(std::remove(waiters_.begin(), waiters_.end(), w), waiters_.end());
}

}  // namespace huysync::util
