// Portable logic for the HuygenSync virtual audio driver (W5): what huysyncd reads from it and writes to
// it, checked here so the Windows adapter is a thin layer of DeviceIoControl calls. Compiled and
// unit-tested on Linux. The layout mirrors driver/windows/huysync_vad/huysync_vad_ioctl.h (the Windows
// adapter static_asserts that they agree).
// Thread-safety: free functions, no state. Not real-time safe (callers are capture workers).
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::backends::wasapi {

inline constexpr std::uint32_t kVadVersion = 1;
inline constexpr std::uint32_t kVadRate = 48000;
inline constexpr std::uint32_t kVadChannels = 2;
inline constexpr std::size_t kVadHeaderBytes = 40;  // sizeof(HUYSYNC_READ_HEADER)
inline constexpr Duration kVadMaxLatency = std::chrono::seconds(5);

struct VadChunk {
  std::size_t frames = 0;
  std::uint64_t first_frame = 0;
  std::uint64_t dropped = 0;     // frames the driver no longer held when we read (we were late)
  std::int64_t qpc_of_next = 0;  // performance-counter ticks at which the frame after these plays
  bool running = false;          // whether any application plays into HuygenSync
};

// Checks the driver's reply (`returned` bytes of `reply`) and copies its frames into `out`. Anything that
// does not add up (wrong version, a frame count that does not match the length, more than `out` holds) is
// an error, never read.
Result<VadChunk> parse_vad_read(std::span<const std::byte> reply, std::size_t returned, std::span<float> out);

// The performance-counter time of the chunk's first frame.
std::int64_t vad_first_frame_qpc(const VadChunk& c, std::int64_t qpc_frequency) noexcept;

// The latency huysyncd tells the driver, in 100 ns units, within 0 .. kVadMaxLatency.
std::int64_t vad_latency_100ns(Duration latency) noexcept;

}  // namespace huysync::backends::wasapi
