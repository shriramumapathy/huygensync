// UNTESTED: written on Linux, never compiled locally.
// WASAPI backend (architecture section 8, Windows):
//   output:   shared-mode, event-driven render client per endpoint (or, opt-in, exclusive mode, polled);
//   float32 stereo at the mix rate (the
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
#include <mutex>
#include <string>

#include "huysync/device/capture_device.hpp"
#include "huysync/device/output_device.hpp"
#include "huysync/ownership/takeover_platform.hpp"
#include "huysync/source/latency_reporter.hpp"
#include "huysync/source/loopback.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::wasapi {

// What the takeover and the provider share (W4): the spare output the desktop's default was moved to. The
// provider leaves it out of the outputs, so HuygenSync never plays into the sound it captures.
class Redirect {
 public:
  void set(std::string endpoint) {
    const std::lock_guard l(mutex_);
    spare_ = std::move(endpoint);
  }
  [[nodiscard]] std::string spare() const {
    const std::lock_guard l(mutex_);
    return spare_;
  }

 private:
  mutable std::mutex mutex_;
  std::string spare_;  // empty: the default is where the desktop had it
};

// `prefer_exclusive` (opt-in): each output opens in exclusive mode where the device allows it (Windows'
// mixer out of the way, as ALSA's hw: on Linux), else in shared mode as before.
std::unique_ptr<device::DeviceProvider> make_provider(util::Clock& clock,
                                                      std::shared_ptr<Redirect> redirect = nullptr,
                                                      bool prefer_exclusive = false);
// The takeover on Windows (W4): moves the desktop's default output to a spare one (choose_spare) with the
// long-stable but undocumented IPolicyConfig, as EarTrumpet and SoundSwitch do; its undo moves it back. No
// sound cards to reserve; Bluetooth stays with Windows.
std::unique_ptr<ownership::TakeoverPlatform> make_takeover(std::shared_ptr<Redirect> redirect);
Result<std::unique_ptr<device::CaptureDevice>> open_default_capture(util::Clock& clock);
std::unique_ptr<source::LoopbackProvider> make_loopback(util::Clock& clock);

// HuygenSync's own driver (W5), when installed: the "HuygenSync" output's sound, read straight from the
// driver, and the speakers' delay told to it so players hold the picture back.
bool vad_installed();
std::unique_ptr<source::LoopbackProvider> make_vad_loopback(util::Clock& clock);
std::unique_ptr<source::LatencyReporter> make_vad_latency();

}  // namespace huysync::backends::wasapi
