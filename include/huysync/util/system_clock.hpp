// SystemClock: the host's monotonic clock (std::chrono::steady_clock, CLOCK_MONOTONIC on Linux and QPC on
// Windows). This is the only place outside tests where real time is read.
// Thread-safety: stateless; safe from any thread. now() is real-time safe.
#pragma once

#include <memory>

#include "huysync/util/clock.hpp"

namespace huysync::util {

class SystemClock final : public Clock {
 public:
  [[nodiscard]] TimePoint now() const noexcept override;
  [[nodiscard]] std::unique_ptr<Waiter> make_waiter() override;
};

}  // namespace huysync::util
