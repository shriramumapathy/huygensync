// OutputDevice and DeviceProvider: the boundary between the engine and every audio output backend.
// Contract:
//   - open() negotiates and reports the real format; the engine converts to it (finding 18).
//   - wait_writable() blocks until the device wants more audio, the timeout passes, or interrupt() is
//     called. It never blocks longer than the timeout. "Wants more audio" means the fillable part of the
//     queue (frames_queued - frames_fixed) is below the requested buffer target, or the device is not
//     running yet. Returning kReady while that queue is at or above the target makes the output thread
//     spin, and at real-time priority the kernel kills the process (RLIMIT_RTTIME).
//   - timing() reports frames written, frames still queued on the host side, and a host timestamp taken
//     together with them. This is the measured position that drives synchronisation.
//   - write() accepts interleaved float frames in the negotiated channel count. A device that recovered
//     from an underrun internally counts it in TimingSnapshot::xruns.
// Thread-safety: one output thread calls wait_writable/timing/write; interrupt() may be called from any
// thread. open/close are called only while the output thread is not using the device.
// Real-time safety: wait_writable, timing, write and interrupt must be real-time safe in implementations.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/device/subscription.hpp"
#include "huysync/timeline/audio_format.hpp"
#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::device {

enum class DeviceKind : std::uint8_t { kBluetooth, kBuiltin, kJack, kHdmi, kUsb, kVirtual };
enum class Codec : std::uint8_t { kSbc, kAac, kAptx, kAptxHd, kLdac, kOther };

std::string_view to_string(DeviceKind k) noexcept;
std::string_view to_string(Codec c) noexcept;

struct DeviceInfo {
  DeviceId id;  // stable: BT address, endpoint id, or card+device
  DeviceKind kind = DeviceKind::kVirtual;
  std::string name;
  std::vector<std::uint32_t> rates;          // preferred first
  std::vector<Codec> codecs;                 // bluetooth only
  std::optional<Duration> reported_latency;  // A2DP delay report, if any
};

struct StreamRequest {
  SampleRate rate = kInternalRate;
  std::uint32_t channels = kInternalChannels;
  Duration buffer_target = std::chrono::milliseconds(40);  // the engine keeps about this much queued
  Duration period = std::chrono::milliseconds(10);         // wake-up granularity
};

struct StreamFormat {
  SampleRate rate;
  std::uint32_t channels = 2;
  timeline::SampleFormat sample = timeline::SampleFormat::kF32;  // what the device takes after conversion
  Frames buffer_size;
  Frames period_size;
};

enum class WaitResult : std::uint8_t { kReady, kTimeout, kError, kInterrupted };

struct TimingSnapshot {
  bool valid = false;
  std::int64_t frames_written = 0;  // total frames accepted since open
  std::int64_t frames_queued = 0;   // of those, not yet consumed by the device
  // Of frames_queued, the part the host can neither fill nor drain: delay downstream of the buffer we
  // write to (a Bluetooth codec and transport). It counts towards when a frame becomes sound, never
  // towards the buffer target. 0 for a plain hardware device.
  std::int64_t frames_fixed = 0;
  TimePoint timestamp{};    // host time the two counts refer to
  std::uint64_t xruns = 0;  // underruns since open
};

class OutputDevice {
 public:
  virtual ~OutputDevice() = default;
  [[nodiscard]] virtual const DeviceInfo& info() const noexcept = 0;
  virtual Result<StreamFormat> open(const StreamRequest& request) = 0;
  virtual WaitResult wait_writable(Duration timeout) = 0;                // HUYSYNC_RT
  [[nodiscard]] virtual TimingSnapshot timing() = 0;                     // HUYSYNC_RT
  virtual Result<std::size_t> write(std::span<const float> frames) = 0;  // HUYSYNC_RT
  virtual void close() = 0;
  // Makes a pending or the next wait_writable() return kInterrupted. HUYSYNC_RT
  virtual void interrupt() noexcept = 0;
};

enum class DeviceChange : std::uint8_t { kAdded, kRemoved, kChanged };
using DeviceCallback = std::function<void(DeviceChange, const DeviceInfo&)>;

class DeviceProvider {  // one per backend
 public:
  virtual ~DeviceProvider() = default;
  [[nodiscard]] virtual std::string_view name() const noexcept = 0;
  virtual std::vector<DeviceInfo> enumerate() = 0;
  virtual Subscription on_change(DeviceCallback cb) = 0;
  virtual std::unique_ptr<OutputDevice> create(const DeviceId& id) = 0;
};

}  // namespace huysync::device
