// WallClock: calendar time, for timestamps that are stored and shown to people (measured_at). Kept apart
// from the monotonic Clock that drives audio; injected the same way so tests are deterministic.
// Thread-safety: implementations are safe from any thread.
#pragma once

#include <atomic>
#include <cstdint>

namespace huysync::util {

class WallClock {
 public:
  virtual ~WallClock() = default;
  [[nodiscard]] virtual std::int64_t unix_seconds() const noexcept = 0;
  // Seconds to add to unix_seconds() for local time (the time zone and daylight saving now).
  [[nodiscard]] virtual std::int64_t local_offset_seconds() const noexcept { return 0; }
};

// Minute of the local day, 0..1439.
int local_minute_of_day(const WallClock& clock) noexcept;

class SystemWallClock final : public WallClock {
 public:
  [[nodiscard]] std::int64_t unix_seconds() const noexcept override;
  [[nodiscard]] std::int64_t local_offset_seconds() const noexcept override;
};

class FakeWallClock final : public WallClock {
 public:
  explicit FakeWallClock(std::int64_t t = 1'790'000'000) noexcept : t_(t) {}
  [[nodiscard]] std::int64_t unix_seconds() const noexcept override { return t_.load(); }
  [[nodiscard]] std::int64_t local_offset_seconds() const noexcept override { return offset_.load(); }
  void set(std::int64_t t) noexcept { t_.store(t); }
  void set_offset(std::int64_t s) noexcept { offset_.store(s); }

 private:
  std::atomic<std::int64_t> t_;
  std::atomic<std::int64_t> offset_{0};
};

}  // namespace huysync::util
