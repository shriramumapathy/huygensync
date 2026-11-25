// LoopbackProvider: system audio as a capture device. On PipeWire this is the monitor of the "HuygenSync"
// virtual sink; on Windows, the virtual endpoint or WASAPI loopback. Implemented by backends.
// Thread-safety: open_loopback() from the control thread.
#pragma once

#include <memory>
#include <string>

#include "huysync/device/capture_device.hpp"

namespace huysync::source {

class LoopbackProvider {
 public:
  virtual ~LoopbackProvider() = default;
  // `label`: what the desktop calls the endpoint while it is open (its volume pop-up, its sound
  // settings): the zone's name, so people see "Main zone", not plumbing.
  virtual Result<std::unique_ptr<device::CaptureDevice>> open_loopback(const std::string& label) = 0;
};

}  // namespace huysync::source
