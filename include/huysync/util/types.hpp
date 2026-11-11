// Strong value types shared by every module: frame counts, timeline positions, sample rates, device ids,
// gains and host time.
// Contract: plain values; arithmetic is only defined where it has a physical meaning (position + frames,
// position - position). Thread-safety: values, no shared state. Real-time safe except DeviceId, which owns
// a string and must not be created on a real-time path.
#pragma once

#include <chrono>
#include <cmath>
#include <compare>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace huysync {

// A count of audio frames (one sample per channel). Signed so differences never wrap.
class Frames {
 public:
  constexpr Frames() noexcept = default;
  constexpr explicit Frames(std::int64_t v) noexcept : v_(v) {}
  [[nodiscard]] constexpr std::int64_t count() const noexcept { return v_; }
  constexpr auto operator<=>(const Frames&) const noexcept = default;
  constexpr Frames operator+(Frames o) const noexcept { return Frames{v_ + o.v_}; }
  constexpr Frames operator-(Frames o) const noexcept { return Frames{v_ - o.v_}; }
  constexpr Frames operator-() const noexcept { return Frames{-v_}; }
  constexpr Frames& operator+=(Frames o) noexcept {
    v_ += o.v_;
    return *this;
  }
  constexpr Frames& operator-=(Frames o) noexcept {
    v_ -= o.v_;
    return *this;
  }

 private:
  std::int64_t v_ = 0;
};

// A position on the master timeline, in frames at the internal rate. Signed 64-bit: positions before the
// stream start are negative instead of wrapping (finding 15), and 2^63 frames never overflow in practice.
class TimelinePos {
 public:
  constexpr TimelinePos() noexcept = default;
  constexpr explicit TimelinePos(std::int64_t v) noexcept : v_(v) {}
  [[nodiscard]] constexpr std::int64_t value() const noexcept { return v_; }
  constexpr auto operator<=>(const TimelinePos&) const noexcept = default;
  constexpr TimelinePos operator+(Frames f) const noexcept { return TimelinePos{v_ + f.count()}; }
  constexpr TimelinePos operator-(Frames f) const noexcept { return TimelinePos{v_ - f.count()}; }
  constexpr Frames operator-(TimelinePos o) const noexcept { return Frames{v_ - o.v_}; }
  constexpr TimelinePos& operator+=(Frames f) noexcept {
    v_ += f.count();
    return *this;
  }

 private:
  std::int64_t v_ = 0;
};

// Frames per second. Zero is not a valid rate; constructors that take external input validate it.
class SampleRate {
 public:
  constexpr SampleRate() noexcept = default;
  constexpr explicit SampleRate(std::uint32_t hz) noexcept : hz_(hz) {}
  [[nodiscard]] constexpr std::uint32_t hz() const noexcept { return hz_; }
  [[nodiscard]] constexpr double as_double() const noexcept { return static_cast<double>(hz_); }
  constexpr auto operator<=>(const SampleRate&) const noexcept = default;

 private:
  std::uint32_t hz_ = 0;
};

inline constexpr SampleRate kInternalRate{48000};
inline constexpr std::uint32_t kInternalChannels = 2;

// Stable identity of an output or input device: a Bluetooth address, an endpoint id, or card+device.
class DeviceId {
 public:
  DeviceId() = default;
  explicit DeviceId(std::string v) : v_(std::move(v)) {}
  [[nodiscard]] const std::string& str() const noexcept { return v_; }
  [[nodiscard]] bool empty() const noexcept { return v_.empty(); }
  auto operator<=>(const DeviceId&) const = default;

 private:
  std::string v_;
};

// A linear amplitude gain. Construction through the factories enforces the range [0, kMaxLinear];
// out-of-range requests are rejected by callers that validate external input.
class Gain {
 public:
  static constexpr float kMaxLinear = 4.0F;  // +12 dB
  constexpr Gain() noexcept = default;
  static constexpr Gain unity() noexcept { return Gain{1.0F}; }
  static constexpr Gain silent() noexcept { return Gain{0.0F}; }
  // Returns false through `ok` if the value is outside the valid range or not finite.
  static constexpr bool is_valid_linear(float v) noexcept { return v >= 0.0F && v <= kMaxLinear; }
  static Gain from_linear_clamped(float v) noexcept {
    if (!(v >= 0.0F)) return silent();
    return Gain{v > kMaxLinear ? kMaxLinear : v};
  }
  static Gain from_db_clamped(float db) noexcept { return from_linear_clamped(std::pow(10.0F, db / 20.0F)); }
  [[nodiscard]] constexpr float linear() const noexcept { return v_; }
  [[nodiscard]] float db() const noexcept { return 20.0F * std::log10(v_); }
  constexpr auto operator<=>(const Gain&) const noexcept = default;

 private:
  constexpr explicit Gain(float v) noexcept : v_(v) {}
  float v_ = 1.0F;
};

// Host time. The epoch is whatever the injected Clock uses; only differences are meaningful.
using Duration = std::chrono::nanoseconds;

struct HostClock {
  using rep = std::int64_t;
  using period = std::nano;
  using duration = Duration;
  using time_point = std::chrono::time_point<HostClock, Duration>;
  static constexpr bool is_steady = true;
  // Deliberately no now(): time must come from an injected Clock.
};
using TimePoint = HostClock::time_point;

constexpr double to_seconds(Duration d) noexcept { return static_cast<double>(d.count()) * 1e-9; }
constexpr double to_ms(Duration d) noexcept { return static_cast<double>(d.count()) * 1e-6; }
inline Duration from_seconds(double s) noexcept {
  return Duration{static_cast<std::int64_t>(std::llround(s * 1e9))};
}
inline Duration from_ms(double ms) noexcept {
  return Duration{static_cast<std::int64_t>(std::llround(ms * 1e6))};
}
constexpr double to_seconds(TimePoint t) noexcept { return to_seconds(t.time_since_epoch()); }

// Duration of `frames` at `rate`, and the frame count closest to `d` at `rate`.
inline Duration frames_to_duration(Frames frames, SampleRate rate) noexcept {
  return from_seconds(static_cast<double>(frames.count()) / rate.as_double());
}
inline Frames duration_to_frames(Duration d, SampleRate rate) noexcept {
  return Frames{static_cast<std::int64_t>(std::llround(to_seconds(d) * rate.as_double()))};
}

}  // namespace huysync

template <>
struct std::hash<huysync::DeviceId> {
  std::size_t operator()(const huysync::DeviceId& id) const noexcept {
    return std::hash<std::string>{}(id.str());
  }
};
