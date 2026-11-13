#include "pipewire_logic.hpp"

#include <algorithm>
#include <cctype>

namespace huysync::backends::pipewire {
namespace {
std::string_view get(const Props& p, std::string_view k) {
  const auto it = p.find(k);
  return it == p.end() ? std::string_view{} : std::string_view(it->second);
}
bool contains(std::string_view hay, std::string_view needle) {
  return std::search(hay.begin(), hay.end(), needle.begin(), needle.end(), [](char a, char b) {
           return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
         }) != hay.end();
}
bool valid_node_name(std::string_view n) {
  return !n.empty() && n.size() <= 200 && std::all_of(n.begin(), n.end(), [](char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '_' || c == ':' || c == '-';
  });
}
}  // namespace

std::string make_device_id(std::string_view node_name) { return "pw:" + std::string(node_name); }

std::optional<std::string> node_name_from_id(std::string_view id) {
  if (!id.starts_with("pw:")) return std::nullopt;
  const auto n = id.substr(3);
  if (!valid_node_name(n)) return std::nullopt;
  return std::string(n);
}

std::optional<device::DeviceInfo> node_to_device(const Props& p) {
  if (get(p, "media.class") != "Audio/Sink") return std::nullopt;
  const auto name = get(p, "node.name");
  if (!valid_node_name(name) || name == kVirtualSinkName) return std::nullopt;
  device::DeviceInfo d;
  d.id = DeviceId{make_device_id(name)};
  const auto desc = get(p, "node.description");
  d.name = std::string(desc.empty() ? name : desc).substr(0, 200);
  const auto api = get(p, "device.api");
  if (api == "bluez5" || contains(name, "bluez")) {
    d.kind = device::DeviceKind::kBluetooth;
    const auto codec = get(p, "api.bluez5.codec");
    if (codec == "sbc" || codec == "sbc_xq")
      d.codecs.push_back(device::Codec::kSbc);
    else if (codec == "aac")
      d.codecs.push_back(device::Codec::kAac);
    else if (codec == "aptx")
      d.codecs.push_back(device::Codec::kAptx);
    else if (codec == "aptx_hd")
      d.codecs.push_back(device::Codec::kAptxHd);
    else if (codec == "ldac")
      d.codecs.push_back(device::Codec::kLdac);
  } else if (contains(get(p, "device.bus"), "usb") || contains(name, "usb")) {
    d.kind = device::DeviceKind::kUsb;
  } else if (contains(name, "hdmi") || contains(desc, "hdmi") || contains(desc, "displayport")) {
    d.kind = device::DeviceKind::kHdmi;
  } else if (contains(desc, "headphone")) {
    d.kind = device::DeviceKind::kJack;
  } else {
    d.kind = device::DeviceKind::kBuiltin;
  }
  d.rates = {48000};
  if (const auto r = get(p, "audio.rate"); !r.empty()) {
    std::uint32_t v = 0;
    for (char c : r) {
      if (c < '0' || c > '9') {
        v = 0;
        break;
      }
      v = v * 10 + static_cast<std::uint32_t>(c - '0');
      if (v > 384000) break;
    }
    if (v >= 8000 && v <= 384000) d.rates = {v};
  }
  return d;
}

std::int64_t queued_frames(const StreamTime& t, std::int64_t ring_frames, std::uint32_t stream_rate,
                           std::uint32_t bytes_per_frame) noexcept {
  const std::int64_t graph = graph_frames(t, stream_rate);
  const auto stream_q =
      bytes_per_frame == 0 ? 0 : static_cast<std::int64_t>(t.queued_bytes / bytes_per_frame);
  return std::max<std::int64_t>(0, ring_frames + stream_q + graph);
}

std::int64_t graph_frames(const StreamTime& t, std::uint32_t stream_rate) noexcept {
  if (t.rate_denom == 0 || stream_rate == 0 || t.delay <= 0) return 0;
  return t.delay * static_cast<std::int64_t>(stream_rate) / static_cast<std::int64_t>(t.rate_denom);
}

}  // namespace huysync::backends::pipewire
