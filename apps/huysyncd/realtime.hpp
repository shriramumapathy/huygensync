// Real-time priority for audio threads, requested from rtkit over D-Bus (desktop Linux), never assumed
// and never by running as root. Falls back to nothing, with one log line, when rtkit is absent or refuses.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>

#include "huysync/engine/engine.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::daemon {

// Requests SCHED_RR for the calling thread at a priority suited to its role. Returns a human-readable
// outcome ("granted priority 18", "rtkit unavailable: ...").
std::string request_realtime(engine::ThreadRole role);

// The same, for another thread of this process, by its id.
std::string request_realtime_for(std::uint64_t tid, std::uint32_t priority);

// Threads an audio library starts inside this process to move our audio on, by name: BlueALSA's ALSA
// plugin starts "pcm-io", which carries every Bluetooth output's audio to BlueALSA. rtkit's priority does
// not pass to threads ours start (SCHED_RESET_ON_FORK), so that thread ran at normal priority, fell behind
// under load and then drained our buffer in a burst: an underrun. This looks for such threads every two
// seconds and has rtkit raise each one, once, to the output threads' priority.
class HelperThreadPromoter {
 public:
  using Report = std::function<void(const std::string& name, std::uint64_t tid, const std::string& outcome)>;
  // How a thread is raised: request_realtime_for in the daemon; something harmless in tests.
  using Raise = std::function<std::string(std::uint64_t tid, std::uint32_t priority)>;
  HelperThreadPromoter(util::Clock& clock, Report report, Raise raise = request_realtime_for);
  ~HelperThreadPromoter();
  HelperThreadPromoter(const HelperThreadPromoter&) = delete;
  HelperThreadPromoter& operator=(const HelperThreadPromoter&) = delete;

  // One look now (also what the thread does every two seconds). Returns how many threads it raised.
  int scan();

 private:
  util::Clock& clock_;
  Report report_;
  Raise raise_;
  std::mutex mutex_;  // scan() runs on its thread and, in tests, on the caller's
  std::set<std::uint64_t> seen_;
  std::unique_ptr<util::Waiter> waiter_;
  std::jthread thread_;  // last: stopped and joined first
};

}  // namespace huysync::daemon
