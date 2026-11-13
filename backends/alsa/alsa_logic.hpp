// Pure ALSA backend logic, separated from the OS calls so it can be unit-tested without a sound card:
// format preference, software parameters, device ids and kinds, error mapping.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/device/output_device.hpp"
#include "huysync/timeline/audio_format.hpp"

namespace huysync::backends::alsa {

// Our preference among the formats a device supports: float, then the widest integer.
std::optional<timeline::SampleFormat> choose_format(
    const std::vector<timeline::SampleFormat>& supported) noexcept;

struct SwParams {
  std::int64_t avail_min;        // wake when this many frames are free...
  std::int64_t start_threshold;  // ...and start playback once this many are queued
};
// The engine keeps `target` frames queued and wakes once per `period`: wake when the queue has fallen to
// target - period, i.e. when buffer - target + period frames are free.
SwParams compute_sw_params(std::int64_t buffer, std::int64_t period, std::int64_t target) noexcept;

// "alsa:hw:CARD=PCH,DEV=3" <-> the ALSA PCM name "hw:CARD=PCH,DEV=3". Card ids are [A-Za-z0-9_-].
std::string make_device_id(std::string_view card_id, int device);
std::optional<std::string> pcm_name_from_id(std::string_view id);

// Kind from the card and device names ALSA reports.
device::DeviceKind classify(std::string_view card_name, std::string_view device_name,
                            std::string_view driver) noexcept;

// Of the `delay` frames ALSA reports, the part that is not in the buffer we fill (buffer - avail): the
// delay a plugin adds downstream of it. 0 for hw: devices; for a Bluetooth PCM it is the codec and
// transport delay, which can exceed the whole buffer target and must not count towards it.
std::int64_t fixed_frames(std::int64_t delay, std::int64_t buffer, std::int64_t avail) noexcept;

// Maps a negative ALSA/errno return to our error kinds.
ErrorCode map_error(int err) noexcept;

}  // namespace huysync::backends::alsa
