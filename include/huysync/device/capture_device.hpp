// CaptureDevice: a microphone or line input. Used by calibration (the laptop's microphone) and by the
// capture source.
// Contract: open() reports the negotiated format, which callers must honour (a 44.1 kHz microphone read as
// 48 kHz would scale every delay by 8 %). read() returns interleaved float frames and the host time at
// which the first of them was captured; consecutive chunks are contiguous unless the gap is reported by a
// jump in that timestamp.
// Thread-safety: one reader thread. Not real-time safe (callers are workers, not audio threads).
#pragma once

#include <cstddef>
#include <memory>
#include <span>

#include "huysync/device/output_device.hpp"

namespace huysync::device {

struct CaptureChunk {
  std::size_t frames = 0;
  // On one continuous line: each chunk starts where the previous one ended, at the nominal rate.
  TimePoint first_frame_time{};
  // This chunk's own measurement of its first frame (from the device's timestamp), jittery but free of
  // the nominal rate's drift; a measurement fits a line through these (calibration::fit_timebase).
  // Unset when the device has none.
  TimePoint measured_time{};
};

class CaptureDevice {
 public:
  virtual ~CaptureDevice() = default;
  [[nodiscard]] virtual const DeviceInfo& info() const noexcept = 0;
  virtual Result<StreamFormat> open(const StreamRequest& request) = 0;
  virtual Result<CaptureChunk> read(std::span<float> out, Duration timeout) = 0;
  virtual void close() = 0;
};

}  // namespace huysync::device
