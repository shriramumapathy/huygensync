#include "device_opener.hpp"

#include <chrono>

namespace huysync::api::detail {

DeviceOpener::DeviceOpener(util::Clock& clock, bool threaded)
    : clock_(clock), threaded_(threaded), waiter_(clock.make_waiter()) {}

DeviceOpener::~DeviceOpener() { stop(); }

void DeviceOpener::start() {
  if (!threaded_ || thread_.joinable()) return;
  thread_ = std::jthread([this](const std::stop_token& st) { loop(st); });
}

void DeviceOpener::stop() {
  if (thread_.joinable()) {
    thread_.request_stop();
    waiter_->notify();
    thread_.join();
  }
  std::deque<std::function<void()>> dropped;
  {
    const std::lock_guard lock(mutex_);
    dropped.swap(queue_);
  }
  // Destroyed here, outside the lock: dropping work can close a device or answer a waiting client.
}

void DeviceOpener::post(std::function<void()> work) {
  {
    const std::lock_guard lock(mutex_);
    queue_.push_back(std::move(work));
  }
  waiter_->notify();
}

std::size_t DeviceOpener::run_pending() {
  std::size_t n = 0;
  for (;;) {
    std::function<void()> work;
    {
      const std::lock_guard lock(mutex_);
      if (queue_.empty()) break;
      work = std::move(queue_.front());
      queue_.pop_front();
    }
    work();
    ++n;
  }
  return n;
}

void DeviceOpener::loop(const std::stop_token& st) {
  while (!st.stop_requested()) {
    run_pending();
    bool empty = false;
    {
      const std::lock_guard lock(mutex_);
      empty = queue_.empty();
    }
    if (empty && !st.stop_requested()) waiter_->wait_until(clock_.now() + std::chrono::seconds(1));
  }
}

}  // namespace huysync::api::detail
