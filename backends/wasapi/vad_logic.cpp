#include "wasapi/vad_logic.hpp"

#include <algorithm>
#include <cstring>

namespace huysync::backends::wasapi {
namespace {

template <typename T>
T load(std::span<const std::byte> b, std::size_t at) {
  T v{};
  std::memcpy(&v, b.data() + at, sizeof(T));
  return v;
}

}  // namespace

Result<VadChunk> parse_vad_read(std::span<const std::byte> reply, std::size_t returned,
                                std::span<float> out) {
  if (returned > reply.size() || returned < kVadHeaderBytes)
    return Error{ErrorCode::kInvalidArgument, "the HuygenSync driver's reply is too short"};
  if (load<std::uint32_t>(reply, 0) != kVadVersion)
    return Error{ErrorCode::kUnsupported, "the HuygenSync driver speaks another version"};
  VadChunk c;
  const auto frames = load<std::uint32_t>(reply, 4);
  c.first_frame = load<std::uint64_t>(reply, 8);
  c.dropped = load<std::uint64_t>(reply, 16);
  c.qpc_of_next = load<std::int64_t>(reply, 24);
  c.running = load<std::uint32_t>(reply, 32) != 0;
  const std::size_t bytes_per_frame = kVadChannels * sizeof(float);
  const std::size_t body = returned - kVadHeaderBytes;
  if (body != static_cast<std::size_t>(frames) * bytes_per_frame)
    return Error{ErrorCode::kInvalidArgument, "the HuygenSync driver's frame count does not match its reply"};
  if (frames > out.size() / kVadChannels)
    return Error{ErrorCode::kInvalidArgument, "the HuygenSync driver returned more frames than asked for"};
  std::memcpy(out.data(), reply.data() + kVadHeaderBytes, body);
  c.frames = frames;
  return c;
}

std::int64_t vad_first_frame_qpc(const VadChunk& c, std::int64_t qpc_frequency) noexcept {
  const auto span_ticks = static_cast<std::int64_t>(c.frames) * qpc_frequency / kVadRate;
  return c.qpc_of_next - span_ticks;
}

std::int64_t vad_latency_100ns(Duration latency) noexcept {
  const auto l = std::clamp(latency, Duration::zero(), Duration(kVadMaxLatency));
  return std::chrono::duration_cast<std::chrono::nanoseconds>(l).count() / 100;
}

}  // namespace huysync::backends::wasapi
