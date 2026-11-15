#include "bluez_logic.hpp"

#include <algorithm>
#include <map>

namespace huysync::backends::bluez {

std::optional<std::string> device_path(std::string_view adapter_path, std::string_view address) {
  if (!device::is_valid_bluetooth_address(address)) return std::nullopt;
  if (!adapter_path.starts_with("/org/bluez/hci")) return std::nullopt;
  std::string p = std::string(adapter_path) + "/dev_";
  for (const char c : address)
    p.push_back(c == ':' ? '_' : static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
  return p;
}

std::optional<std::string> address_from_path(std::string_view path) {
  const auto at = path.rfind("/dev_");
  if (at == std::string_view::npos) return std::nullopt;
  std::string a(path.substr(at + 5));
  if (a.size() != 17) return std::nullopt;
  std::replace(a.begin(), a.end(), '_', ':');
  if (!device::is_valid_bluetooth_address(a)) return std::nullopt;
  return a;
}

std::optional<std::string> find_adapter(const DbusDict& objects) {
  for (const auto& [path, ifaces] : objects) {
    const auto* d = ifaces.dict();
    if (d && d->contains("org.bluez.Adapter1")) return path;
  }
  return std::nullopt;
}

bool is_audio_sink_uuid(std::string_view uuid) noexcept {
  constexpr std::string_view kA2dpSink = "0000110b-0000-1000-8000-00805f9b34fb";
  return uuid.size() == kA2dpSink.size() &&
         std::equal(uuid.begin(), uuid.end(), kA2dpSink.begin(),
                    [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
}

Duration delay_from_dbus(std::int64_t tenths) noexcept { return std::chrono::microseconds(tenths * 100); }

std::vector<device::BluetoothDevice> parse_devices(const DbusDict& objects) {
  std::map<std::string, device::BluetoothDevice> by_path;
  for (const auto& [path, ifaces] : objects) {
    const auto* d = ifaces.dict();
    if (!d) continue;
    const auto it = d->find("org.bluez.Device1");
    if (it == d->end() || !it->second.dict()) continue;
    const auto& props = *it->second.dict();
    device::BluetoothDevice dev;
    const auto addr = props.find("Address");
    if (addr == props.end() || !addr->second.str() ||
        !device::is_valid_bluetooth_address(*addr->second.str()))
      continue;
    dev.address = DeviceId{*addr->second.str()};
    for (const char* key : {"Alias", "Name"}) {
      if (const auto n = props.find(key); n != props.end() && n->second.str() && dev.name.empty()) {
        dev.name = n->second.str()->substr(0, 248);  // the Bluetooth name limit; names are untrusted input
      }
    }
    auto flag = [&](const char* key) {
      const auto f = props.find(key);
      return f != props.end() && f->second.boolean() && *f->second.boolean();
    };
    dev.paired = flag("Paired");
    dev.trusted = flag("Trusted");
    dev.connected = flag("Connected");
    dev.audio_sink = false;
    if (const auto u = props.find("UUIDs"); u != props.end() && u->second.array()) {
      for (const auto& uuid : *u->second.array()) {
        if (uuid.str() && is_audio_sink_uuid(*uuid.str())) dev.audio_sink = true;
      }
    }
    if (const auto r = props.find("RSSI"); r != props.end()) {
      std::int64_t v = 0;
      if (r->second.integer(v) && v >= -127 && v <= 20) dev.rssi = static_cast<std::int16_t>(v);
    }
    // Speakers that report their charge do it on the same object (org.bluez.Battery1, 0..100).
    if (const auto b = d->find("org.bluez.Battery1"); b != d->end() && b->second.dict()) {
      const auto& bp = *b->second.dict();
      std::int64_t v = 0;
      if (const auto pc = bp.find("Percentage");
          pc != bp.end() && pc->second.integer(v) && v >= 0 && v <= 100)
        dev.battery = static_cast<std::uint8_t>(v);
    }
    by_path[path] = std::move(dev);
  }
  // Delay reports live on MediaTransport1 objects whose Device property points at the device.
  for (const auto& [path, ifaces] : objects) {
    const auto* d = ifaces.dict();
    if (!d) continue;
    const auto it = d->find("org.bluez.MediaTransport1");
    if (it == d->end() || !it->second.dict()) continue;
    const auto& props = *it->second.dict();
    const auto dev = props.find("Device");
    const auto delay = props.find("Delay");
    if (dev == props.end() || delay == props.end() || !dev->second.path()) continue;
    std::int64_t tenths = 0;
    if (!delay->second.integer(tenths) || tenths < 0 || tenths > 50000) continue;
    if (auto owner = by_path.find(dev->second.path()->path); owner != by_path.end()) {
      owner->second.delay_report = delay_from_dbus(tenths);
    }
  }
  std::vector<device::BluetoothDevice> out;
  for (auto& [p, d] : by_path) out.push_back(std::move(d));
  return out;
}

}  // namespace huysync::backends::bluez
