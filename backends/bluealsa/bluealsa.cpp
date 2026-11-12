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
  device::DeviceInfo info;
  info.id = DeviceId{"bluealsa:" + dev.address.str()};
  info.kind = device::DeviceKind::kBluetooth;
  info.name = dev.name;
  info.reported_latency = dev.delay_report;
  info.rates = {48000, 44100};
  return alsa::make_output(std::move(info), kPcmName, clock, std::move(*config));
}

}  // namespace huysync::backends::bluealsa
