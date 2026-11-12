// Portable WASAPI backend logic: compiled and unit-tested on Linux, used by the Windows adapters.
// Endpoint classification, ids, UTF-16 <-> UTF-8, and turning IAudioClock readings into our time base.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "huysync/device/output_device.hpp"

namespace huysync::backends::wasapi {

// EndpointFormFactor values from mmdeviceapi.h (repeated here so this file has no Windows headers).
enum class FormFactor : std::uint32_t {
  kRemoteNetwork = 0,
  kSpeakers = 1,
  kLineLevel = 2,
  kHeadphones = 3,
  kMicrophone = 4,
  kHeadset = 5,
  kHandset = 6,
  kUnknownDigitalPassthrough = 7,
  kSpdif = 8,
  kDigitalAudioDisplayDevice = 9,  // HDMI / DisplayPort
  kUnknown = 10,
};

// `enumerator` is PKEY_Device_EnumeratorName: "BTHENUM" / "BTHLEDEVICE" for Bluetooth, "USB" for USB.
device::DeviceKind classify(FormFactor ff, std::string_view enumerator) noexcept;

std::string make_device_id(std::string_view endpoint_id_utf8);
std::optional<std::string> endpoint_from_id(std::string_view id);

std::string utf16_to_utf8(std::u16string_view s);
std::u16string utf8_to_utf16(std::string_view s);

// IAudioClock::GetPosition gives a position in units of GetFrequency() and a QPC time in 100 ns units.
std::int64_t position_to_frames(std::uint64_t position, std::uint64_t frequency, std::uint32_t rate) noexcept;
TimePoint qpc100ns_to_time(std::uint64_t qpc_100ns) noexcept;

// REFERENCE_TIME (100 ns) for a duration.
std::int64_t to_reference_time(Duration d) noexcept;

}  // namespace huysync::backends::wasapi
