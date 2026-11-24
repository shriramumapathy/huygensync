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

namespace {

bool same_name(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    if (lower(a[i]) != lower(b[i])) return false;
  }
  return true;
}

constexpr std::size_t kMaxCodecs = 32;
constexpr std::size_t kMaxCodecName = 32;

}  // namespace

std::map<std::string, BlueAlsaPcm> parse_bluealsa_pcms(const DbusDict& pcms) {
  std::map<std::string, BlueAlsaPcm> out;
  for (const auto& [path, value] : pcms) {
    const auto* props = value.dict();
    if (!props) continue;
    auto text = [&](const char* key) -> const std::string* {
      const auto it = props->find(key);
      return it == props->end() ? nullptr : it->second.str();
    };
    const auto* transport = text("Transport");
    const auto* mode = text("Mode");
    if (!transport || !transport->starts_with("A2DP-source") || !mode || *mode != "sink") continue;
    const auto dev = props->find("Device");
    if (dev == props->end() || !dev->second.path()) continue;
    const auto address = address_from_path(dev->second.path()->path);
    if (!address) continue;
    BlueAlsaPcm pcm{path, {}};
    if (const auto* codec = text("Codec"); codec && codec->size() <= kMaxCodecName) pcm.codec = *codec;
    out[*address] = std::move(pcm);
  }
  return out;
}

std::map<std::string, BlueAlsaPcm> parse_bluealsa_objects(const DbusDict& objects) {
  DbusDict pcms;
  for (const auto& [path, value] : objects) {
    const auto* ifaces = value.dict();
    if (!ifaces) continue;
    if (const auto pcm = ifaces->find("org.bluealsa.PCM1"); pcm != ifaces->end())
      pcms.emplace(path, pcm->second);
  }
  return parse_bluealsa_pcms(pcms);
}

std::map<std::string, std::uint8_t> parse_bluealsa_batteries(const DbusDict& objects) {
  std::map<std::string, std::uint8_t> out;
  for (const auto& [path, value] : objects) {
    const auto* ifaces = value.dict();
    if (!ifaces) continue;
    const auto rfcomm = ifaces->find("org.bluealsa.RFCOMM1");
    if (rfcomm == ifaces->end() || !rfcomm->second.dict()) continue;
    // "/org/bluealsa/hci0/dev_AA_BB_CC_DD_EE_FF/rfcomm": the device's own path is the part before.
    const auto slash = path.rfind('/');
    if (slash == std::string::npos) continue;
    const auto address = address_from_path(std::string_view(path).substr(0, slash));
    if (!address) continue;
    const auto& props = *rfcomm->second.dict();
    std::int64_t v = -1;
    if (const auto b = props.find("Battery"); b != props.end() && b->second.integer(v) && v >= 0 && v <= 100)
      out[*address] = static_cast<std::uint8_t>(v);
  }
  return out;
}

void apply_batteries(std::vector<device::BluetoothDevice>& devices,
                     const std::map<std::string, std::uint8_t>& batteries) {
  for (auto& d : devices) {
    if (d.battery) continue;
    if (const auto b = batteries.find(d.address.str()); b != batteries.end()) d.battery = b->second;
  }
}

std::vector<std::string> parse_bluealsa_codecs(const DbusValue& reply) {
  std::vector<std::string> out;
  auto add = [&](const std::string& name) {
    if (!name.empty() && name.size() <= kMaxCodecName && out.size() < kMaxCodecs) out.push_back(name);
  };
  if (const auto* d = reply.dict()) {
    for (const auto& [name, props] : *d) add(name);
  } else if (const auto* a = reply.array()) {
    for (const auto& item : *a) {
      if (const auto* s = item.str()) {
        add(*s);
      } else if (const auto* st = item.array(); st && !st->empty() && st->front().str()) {
        add(*st->front().str());
      }
    }
  }
  return out;
}

device::Codec codec_from_bluealsa(std::string_view name) noexcept {
  using device::Codec;
  if (same_name(name, "SBC")) return Codec::kSbc;
  if (same_name(name, "AAC")) return Codec::kAac;
  if (same_name(name, "aptX")) return Codec::kAptx;
  if (same_name(name, "aptX-HD")) return Codec::kAptxHd;
  if (same_name(name, "LDAC")) return Codec::kLdac;
  return Codec::kOther;
}

void apply_codecs(std::vector<device::BluetoothDevice>& devices,
                  const std::map<std::string, BlueAlsaPcm>& pcms,
                  const std::map<std::string, std::vector<std::string>>& available) {
  for (auto& d : devices) {
    d.codec.reset();
    d.codec_name.clear();
    d.codecs.clear();
    const auto pcm = pcms.find(d.address.str());
    if (pcm == pcms.end()) continue;
    if (!pcm->second.codec.empty()) {
      d.codec = codec_from_bluealsa(pcm->second.codec);
      d.codec_name = pcm->second.codec;
    }
    if (const auto a = available.find(d.address.str()); a != available.end()) {
      for (const auto& name : a->second) {
        const auto c = codec_from_bluealsa(name);
        if (c != device::Codec::kOther && std::find(d.codecs.begin(), d.codecs.end(), c) == d.codecs.end())
          d.codecs.push_back(c);
      }
    }
  }
}

std::optional<std::string> bluealsa_name_for(device::Codec codec, const std::vector<std::string>& available) {
  if (codec == device::Codec::kOther) return std::nullopt;
  for (const auto& name : available) {
    if (codec_from_bluealsa(name) == codec) return name;
  }
  return std::nullopt;
}

}  // namespace huysync::backends::bluez
