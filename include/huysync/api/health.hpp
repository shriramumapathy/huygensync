// Output health: how well one output has held its stream lately, as one word to show next to it.
// Contract: `rate_health` is a pure function of what went wrong inside the window. `HealthTracker` keeps
// one sample of each output's counters per second and answers with the difference across the window, so a
// speaker that dropped out an hour ago is healthy again.
// Thread-safety: none; the API's control thread. Not real-time safe (allocates).
#pragma once

#include <cstdint>
#include <deque>
#include <map>
#include <string_view>

#include "huysync/util/types.hpp"

namespace huysync::api {

enum class Health : std::uint8_t { kGood, kFair, kPoor };
std::string_view to_string(Health h) noexcept;

// What happened to one output within the window.
struct HealthWindow {
  std::uint64_t xruns = 0;       // the device ran dry
  std::uint64_t resyncs = 0;     // it had to be put back in time with a jump
  std::uint64_t reconnects = 0;  // it was lost and reopened
  bool away = false;             // it is lost now
};

// Good: nothing audible. Fair: a glitch or two. Poor: it is away, it dropped out, or it keeps glitching.
Health rate_health(const HealthWindow& w) noexcept;

class HealthTracker {
 public:
  static constexpr Duration kWindow = std::chrono::seconds(60);
  static constexpr Duration kSampleEvery = std::chrono::seconds(1);

  // The output's counters as they are now. Counters that went down (the output was added again) restart
  // the history.
  void update(const DeviceId& id, TimePoint now, std::uint64_t xruns, std::uint64_t resyncs,
              std::uint64_t reconnects, bool away);
  [[nodiscard]] HealthWindow window(const DeviceId& id) const;
  void forget(const DeviceId& id) { outputs_.erase(id); }

 private:
  struct Sample {
    TimePoint at{};
    std::uint64_t xruns = 0;
    std::uint64_t resyncs = 0;
    std::uint64_t reconnects = 0;
  };
  struct History {
    std::deque<Sample> samples;  // oldest first; the last one is always the newest counters
    bool away = false;
  };
  std::map<DeviceId, History> outputs_;
};

}  // namespace huysync::api
