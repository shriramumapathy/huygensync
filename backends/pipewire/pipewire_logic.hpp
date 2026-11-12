// Pure PipeWire backend logic: which nodes are outputs, how they are classified and named, and how the
// stream clock becomes a timing snapshot.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "huysync/device/output_device.hpp"

namespace huysync::backends::pipewire {

using Props = std::map<std::string, std::string, std::less<>>;

inline constexpr const char* kVirtualSinkName = "huysync_sink";
inline constexpr const char* kVirtualSinkDescription = "HuygenSync";

// An Audio/Sink node becomes an output, except our own virtual sink (playing to it would loop).
std::optional<device::DeviceInfo> node_to_device(const Props& p);
// "pw:<node.name>" <-> node.name; node names are [A-Za-z0-9._:-]{1,200}.
std::string make_device_id(std::string_view node_name);
std::optional<std::string> node_name_from_id(std::string_view id);

struct StreamTime {
  std::int64_t now_ns = 0;         // pw_time.now (CLOCK_MONOTONIC)
  std::int64_t delay = 0;          // pw_time.delay, in graph samples
  std::uint64_t queued_bytes = 0;  // pw_time.queued
  std::uint32_t rate_denom = 0;    // pw_time.rate.denom (graph rate)
};
// Frames between "written by HuygenSync" and "leaving the graph": our ring, the stream's queue and the
// graph's delay converted to the stream rate.
std::int64_t queued_frames(const StreamTime& t, std::int64_t ring_frames, std::uint32_t stream_rate,
                           std::uint32_t bytes_per_frame) noexcept;

}  // namespace huysync::backends::pipewire
