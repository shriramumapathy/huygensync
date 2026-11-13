#include "bluealsa.hpp"

#include "alsa/alsa_output.hpp"

namespace huysync::backends::bluealsa {

std::optional<std::string> raw_pcm_config(std::string_view address, std::string_view profile) {
  if (!device::is_valid_bluetooth_address(address)) return std::nullopt;
  if (profile != "a2dp" && profile != "sco") return std::nullopt;
  return std::string("pcm.") + kPcmName + " {\n  type bluealsa\n  device \"" + std::string(address) +
         "\"\n  profile \"" + std::string(profile) + "\"\n}\n";
}

std::unique_ptr<device::OutputDevice> make_output(const device::BluetoothDevice& dev, util::Clock& clock) {
  auto config = raw_pcm_config(dev.address.str());
  if (!config) return nullptr;
  return alsa::make_output(device_info(dev), kPcmName, clock, std::move(*config));
}

std::string make_device_id(std::string_view address) { return "bluealsa:" + std::string(address); }

std::optional<std::string> address_from_id(std::string_view id) {
  constexpr std::string_view prefix = "bluealsa:";
  if (!id.starts_with(prefix)) return std::nullopt;
  id.remove_prefix(prefix.size());
  if (!device::is_valid_bluetooth_address(id)) return std::nullopt;
  return std::string(id);
}

device::DeviceInfo device_info(const device::BluetoothDevice& dev) {
  device::DeviceInfo info;
  info.id = DeviceId{make_device_id(dev.address.str())};
  info.kind = device::DeviceKind::kBluetooth;
  info.name = dev.name.empty() ? dev.address.str() : dev.name;
  info.reported_latency = dev.delay_report;
  info.rates = {48000, 44100};
  return info;
}

}  // namespace huysync::backends::bluealsa
