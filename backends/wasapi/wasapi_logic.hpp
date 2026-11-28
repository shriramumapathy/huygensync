// Portable WASAPI backend logic: compiled and unit-tested on Linux, used by the Windows adapters.
// Endpoint classification, ids, UTF-16 <-> UTF-8, and turning IAudioClock readings into our time base.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/device/output_device.hpp"
#include "huysync/timeline/audio_format.hpp"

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

// An active output endpoint as the takeover sees it.
struct Endpoint {
  std::string id;    // the endpoint id (UTF-8)
  std::string name;  // its friendly name ("CABLE Input (VB-Audio Virtual Cable)")
  FormFactor form = FormFactor::kUnknown;
  bool bluetooth = false;
};
// Whether an output makes no sound of its own: a virtual audio cable (VB-CABLE, VoiceMeeter's inputs and the
// like), recognised by its name.
bool is_virtual_cable(const Endpoint& e);
// Whether it is the output of HuygenSync's own driver (W5), which is silent too and reports the
// speakers' delay to players; preferred over any cable.
bool is_huygensync_output(const Endpoint& e);
// The output the desktop's default moves to while HuygenSync holds the outputs (W4). Only one that makes no
// sound of its own: everything the desktop plays must be heard through HuygenSync, in time, and never also
// straight from the spare (an HDMI screen or a receiver on S/PDIF would play it unsynced). So HuygenSync's
// own output when its driver is installed, else a virtual cable; never the current default. Nothing when
// there is none: the takeover then leaves the default alone and says to install one (VB-CABLE is free).
std::optional<std::string> choose_spare(const std::vector<Endpoint>& endpoints, std::string_view default_id);

// The formats an exclusive-mode stream is offered, best first (W4, opt-in): what Windows is told, and how
// the engine's float samples are written for it. Windows keeps 24 valid bits in the HIGH bits of a 32-bit
// container, so that one is written as full 32-bit samples (timeline kS32), never as kS24In32 (low bits).
struct ExclusiveFormat {
  bool is_float = false;
  std::uint16_t container_bits = 32;
  std::uint16_t valid_bits = 32;
  timeline::SampleFormat write_as = timeline::SampleFormat::kF32;
};
const std::vector<ExclusiveFormat>& exclusive_formats();

// REFERENCE_TIME (100 ns) for a duration.
std::int64_t to_reference_time(Duration d) noexcept;

}  // namespace huysync::backends::wasapi
