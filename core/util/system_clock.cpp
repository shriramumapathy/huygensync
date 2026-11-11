#include "huysync/util/system_clock.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace huysync::util {
namespace {

class SystemWaiter final : public Waiter {
 public:
  void notify() noexcept override {
    {
      const std::lock_guard lock(mutex_);
      notified_ = true;
    }
    cv_.notify_all();
  }

  bool wait_until(TimePoint deadline) override {
    const auto steady_deadline = std::chrono::steady_clock::time_point{
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(deadline.time_since_epoch())};
    std::unique_lock lock(mutex_);
    const bool woke = cv_.wait_until(lock, steady_deadline, [this] { return notified_; });
    notified_ = false;
    return woke;
  }

 private:
  std::mutex mutex_;
  std::condition_variable cv_;
  bool notified_ = false;
};

}  // namespace

TimePoint SystemClock::now() const noexcept {
  return TimePoint{std::chrono::duration_cast<Duration>(std::chrono::steady_clock::now().time_since_epoch())};
}

std::unique_ptr<Waiter> SystemClock::make_waiter() { return std::make_unique<SystemWaiter>(); }

}  // namespace huysync::util
