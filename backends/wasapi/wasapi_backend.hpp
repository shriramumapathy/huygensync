// UNTESTED: written on Linux, never compiled locally.
// WASAPI backend (architecture section 8, Windows):
//   output:   shared-mode, event-driven render client per endpoint; float32 stereo at the mix rate (the
//             engine converts); timing from IAudioClock::GetPosition (device position + QPC timestamp),
//             which feeds the same delay-locked loop as ALSA's status timestamps.
//   provider: MMDevice enumeration of active render endpoints, with IMMNotificationClient change events.
//   capture:  the default capture endpoint (the laptop microphone for calibration).
//   loopback: WASAPI loopback on the default render endpoint, the driverless system-audio fallback (its
//             limit: the looped-back device itself plays undelayed).
// COM: every thread that calls into these objects must have called CoInitializeEx (the Windows service
// does it in the engine's on_thread_start hook).
#pragma once

#include <memory>

#include "huysync/device/capture_device.hpp"
#include "huysync/device/output_device.hpp"
#include "huysync/source/loopback.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::wasapi {

std::unique_ptr<device::DeviceProvider> make_provider(util::Clock& clock);
Result<std::unique_ptr<device::CaptureDevice>> open_default_capture(util::Clock& clock);
std::unique_ptr<source::LoopbackProvider> make_loopback(util::Clock& clock);

}  // namespace huysync::backends::wasapi
