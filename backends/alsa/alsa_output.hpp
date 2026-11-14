// ALSA backend: hw: playback and capture devices opened directly, with no plug layer converting
// silently behind our back (finding 18): the negotiated rate, format and buffer are read back and
// reported, and HuygenSync converts to them itself.
//   AlsaOutput: wait = poll on the PCM descriptors (plus an eventfd for interrupt) with a timeout; one
//               snd_pcm_status per wake gives delay and a monotonic timestamp taken together; underruns are
//               recovered with snd_pcm_prepare and counted.
//   AlsaCapture: the same for capture (the laptop microphone for calibration, line-in).
//   AlsaProvider: enumerates cards and PCM devices. Plain ALSA has no hot-plug notifications here; the
//               subscription is valid but never fires.
// Thread-safety: as OutputDevice/CaptureDevice/DeviceProvider.
#pragma once

#include <memory>
#include <optional>
#include <string>

#include "huysync/device/capture_device.hpp"
#include "huysync/device/output_device.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::alsa {

// `pcm_name` is any ALSA PCM name ("hw:CARD=PCH,DEV=0", "null"); `config` optionally defines it (used by
// the BlueALSA backend to open the raw bluealsa PCM type).
// `clock` supplies the timestamp before the stream runs (ALSA's own timestamps start with playback); both
// are CLOCK_MONOTONIC.
std::unique_ptr<device::OutputDevice> make_output(device::DeviceInfo info, std::string pcm_name,
                                                  util::Clock& clock, std::string config = {});
std::unique_ptr<device::CaptureDevice> make_capture(device::DeviceInfo info, std::string pcm_name,
                                                    util::Clock& clock);
// The first capture device of the first card that has one ("hw:CARD=PCH,DEV=0"): the laptop's microphone
// on most machines. Used when the daemon holds the cards, because ALSA's "default" then leads to a sound
// server that no longer has them.
std::optional<std::string> first_capture_pcm();
std::unique_ptr<device::DeviceProvider> make_provider(util::Clock& clock);

}  // namespace huysync::backends::alsa
