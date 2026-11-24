// Pure BlueZ logic: object paths, and turning org.freedesktop.DBus.ObjectManager.GetManagedObjects into
// BluetoothDevice records (Device1 properties plus MediaTransport1.Delay, the A2DP delay report in units
// of 1/10 ms). Also BlueALSA's side of a speaker (org.bluealsa): its playback PCM and codecs.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/device/bluetooth_manager.hpp"

#include "dbus_value.hpp"

namespace huysync::backends::bluez {

// "/org/bluez/hci0/dev_AA_BB_CC_DD_EE_FF" for a validated address; nullopt otherwise.
std::optional<std::string> device_path(std::string_view adapter_path, std::string_view address);
std::optional<std::string> address_from_path(std::string_view path);
// The first object implementing org.bluez.Adapter1.
std::optional<std::string> find_adapter(const DbusDict& managed_objects);
std::vector<device::BluetoothDevice> parse_devices(const DbusDict& managed_objects);
// True for the A2DP sink service class: the device plays audio.
bool is_audio_sink_uuid(std::string_view uuid) noexcept;
// MediaTransport1.Delay -> duration.
Duration delay_from_dbus(std::int64_t tenths_of_ms) noexcept;

// BlueALSA's PCM that plays to one speaker: where SelectCodec is called, and the codec in use.
struct BlueAlsaPcm {
  std::string path;
  std::string codec;  // BlueALSA's name, "SBC", "aptX-HD", ...
};
// From org.bluealsa.Manager1.GetPCMs (a{oa{sv}}): the A2DP playback PCMs (transport "A2DP-source", mode
// "sink"), keyed by the speaker's address. Anything malformed is left out.
std::map<std::string, BlueAlsaPcm> parse_bluealsa_pcms(const DbusDict& pcms);
// From org.freedesktop.DBus.ObjectManager.GetManagedObjects on BlueALSA (a{oa{sa{sv}}}), the only way
// BlueALSA 4 lists its PCMs (GetPCMs is gone): the objects that carry org.bluealsa.PCM1, read as above.
std::map<std::string, BlueAlsaPcm> parse_bluealsa_objects(const DbusDict& objects);
// From the same reply: the charge each speaker reports over its hands-free link (org.bluealsa.RFCOMM1
// "Battery", 0..100), keyed by address. Only when BlueALSA runs its hands-free profile (hfp-ag); a value
// outside 0..100 means it has not said. Earbuds that report no BlueZ Battery1 often report this.
std::map<std::string, std::uint8_t> parse_bluealsa_batteries(const DbusDict& objects);
// The battery BlueZ does not know, from BlueALSA: fills each device's battery only where it has none.
void apply_batteries(std::vector<device::BluetoothDevice>& devices,
                     const std::map<std::string, std::uint8_t>& batteries);
// From org.bluealsa.PCM1.GetCodecs: the codec names. BlueALSA 4 answers a{sa{sv}} keyed by name; an array
// of names, or of (name, properties) structs, is accepted too. At most 32 names of at most 32 bytes.
std::vector<std::string> parse_bluealsa_codecs(const DbusValue& reply);
// BlueALSA's codec names, compared without regard to case. kOther for a codec we have no name for.
device::Codec codec_from_bluealsa(std::string_view name) noexcept;
// Fills codec, codec_name and codecs of each device that has a playback PCM. `available` is keyed by
// address, as the PCMs are.
void apply_codecs(std::vector<device::BluetoothDevice>& devices,
                  const std::map<std::string, BlueAlsaPcm>& pcms,
                  const std::map<std::string, std::vector<std::string>>& available);
// The name to send in SelectCodec for `codec`: the one BlueALSA listed for this speaker.
std::optional<std::string> bluealsa_name_for(device::Codec codec, const std::vector<std::string>& available);

}  // namespace huysync::backends::bluez
