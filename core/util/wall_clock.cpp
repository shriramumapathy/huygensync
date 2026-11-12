#include "huysync/util/wall_clock.hpp"

#include <chrono>

namespace huysync::util {

std::int64_t SystemWallClock::unix_seconds() const noexcept {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

}  // namespace huysync::util
