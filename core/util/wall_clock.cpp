#include "huysync/util/wall_clock.hpp"

#include <chrono>

namespace huysync::util {

std::int64_t SystemWallClock::unix_seconds() const noexcept {
  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::int64_t SystemWallClock::local_offset_seconds() const noexcept {
  try {
    const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
    return std::chrono::current_zone()->get_info(now).offset.count();
  } catch (...) {
    return 0;  // no time zone database: UTC
  }
}

int local_minute_of_day(const WallClock& clock) noexcept {
  constexpr std::int64_t kDay = 86400;
  const std::int64_t local = clock.unix_seconds() + clock.local_offset_seconds();
  return static_cast<int>(((local % kDay) + kDay) % kDay / 60);
}

}  // namespace huysync::util
