// Internal: DeviceOpener, a zone's worker for device I/O that would otherwise hold up the control thread
// (finding a device and opening it: a Bluetooth link can take hundreds of milliseconds). Work runs one item
// at a time, in order, on its own thread; it touches only devices that are not yet in the engine, and hands
// its results back with the executor's post(), so every change to the group still happens on the control
// thread, one at a time (finding 12). Not the job queue: a job (a calibration) can run for seconds, and
// adding a speaker must not wait behind it.
// Deterministic mode: no thread; run_pending() runs what is queued on the caller's thread.
// Thread-safety: post() from any thread; run_pending() from one. Not real-time safe.
#pragma once

#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <thread>

#include "huysync/util/clock.hpp"

namespace huysync::api::detail {

class DeviceOpener {
 public:
  DeviceOpener(util::Clock& clock, bool threaded);
  ~DeviceOpener();
  DeviceOpener(const DeviceOpener&) = delete;
  DeviceOpener& operator=(const DeviceOpener&) = delete;

  void start();
  // Stops and joins the thread; whatever is still queued is dropped (its owners see it never finish).
  void stop();
  void post(std::function<void()> work);
  std::size_t run_pending();

 private:
  void loop(const std::stop_token& st);

  util::Clock& clock_;
  bool threaded_;
  std::unique_ptr<util::Waiter> waiter_;
  std::mutex mutex_;
  std::deque<std::function<void()>> queue_;
  std::jthread thread_;
};

}  // namespace huysync::api::detail
