#include "wasapi_logic.hpp"

#include <cctype>

namespace huysync::backends::wasapi {

device::DeviceKind classify(FormFactor ff, std::string_view enumerator) noexcept {
  if (enumerator == "BTHENUM" || enumerator == "BTHLEDEVICE" || enumerator == "BTHHFENUM")
    return device::DeviceKind::kBluetooth;
  if (enumerator == "USB") return device::DeviceKind::kUsb;
  switch (ff) {
    case FormFactor::kDigitalAudioDisplayDevice:
      return device::DeviceKind::kHdmi;
    case FormFactor::kHeadphones:
    case FormFactor::kHeadset:
    case FormFactor::kLineLevel:
      return device::DeviceKind::kJack;
    case FormFactor::kRemoteNetwork:
      return device::DeviceKind::kVirtual;
    default:
      return device::DeviceKind::kBuiltin;
  }
}

std::string make_device_id(std::string_view endpoint) { return "wasapi:" + std::string(endpoint); }

std::optional<std::string> endpoint_from_id(std::string_view id) {
  if (!id.starts_with("wasapi:") || id.size() == 7 || id.size() > 300) return std::nullopt;
  const auto ep = id.substr(7);
  for (const char c : ep) {
    if (static_cast<unsigned char>(c) < 0x20) return std::nullopt;
  }
  return std::string(ep);
}

std::string utf16_to_utf8(std::u16string_view s) {
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i) {
    std::uint32_t cp = s[i];
    if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] <= 0xDFFF) {
      cp = 0x10000 + ((cp - 0xD800) << 10) + (static_cast<std::uint32_t>(s[i + 1]) - 0xDC00);
      ++i;
    } else if (cp >= 0xD800 && cp <= 0xDFFF) {
      cp = 0xFFFD;  // a lone surrogate
    }
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xC0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (cp >> 18));
      out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }
  return out;
}

std::u16string utf8_to_utf16(std::string_view s) {
  std::u16string out;
  for (std::size_t i = 0; i < s.size();) {
    const auto c = static_cast<unsigned char>(s[i]);
    std::uint32_t cp = 0xFFFD;
    std::size_t n = 1;
    if (c < 0x80) {
      cp = c;
    } else if ((c >> 5) == 0x6 && i + 1 < s.size()) {
      cp = ((c & 0x1FU) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3FU);
      n = 2;
    } else if ((c >> 4) == 0xE && i + 2 < s.size()) {
      cp = ((c & 0x0FU) << 12) | ((static_cast<unsigned char>(s[i + 1]) & 0x3FU) << 6) |
           (static_cast<unsigned char>(s[i + 2]) & 0x3FU);
      n = 3;
    } else if ((c >> 3) == 0x1E && i + 3 < s.size()) {
      cp = ((c & 0x07U) << 18) | ((static_cast<unsigned char>(s[i + 1]) & 0x3FU) << 12) |
           ((static_cast<unsigned char>(s[i + 2]) & 0x3FU) << 6) |
           (static_cast<unsigned char>(s[i + 3]) & 0x3FU);
      n = 4;
    }
    i += n;
    if (cp >= 0x10000) {
      cp -= 0x10000;
      out += static_cast<char16_t>(0xD800 + (cp >> 10));
      out += static_cast<char16_t>(0xDC00 + (cp & 0x3FF));
    } else {
      out += static_cast<char16_t>(cp);
    }
  }
  return out;
}

std::int64_t position_to_frames(std::uint64_t position, std::uint64_t frequency,
                                std::uint32_t rate) noexcept {
  if (frequency == 0) return 0;
  // position / frequency seconds, in frames, without overflowing for long sessions.
  const std::uint64_t whole = position / frequency;
  const std::uint64_t rest = position % frequency;
  return static_cast<std::int64_t>(whole * rate + rest * rate / frequency);
}

TimePoint qpc100ns_to_time(std::uint64_t qpc_100ns) noexcept {
  return TimePoint{Duration{static_cast<std::int64_t>(qpc_100ns) * 100}};
}

std::int64_t to_reference_time(Duration d) noexcept { return d.count() / 100; }

bool is_virtual_cable(const Endpoint& e) {
  std::string n;
  for (const char c : e.name) n += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (const char* mark : {"vb-audio", "cable input", "voicemeeter", "virtual audio cable", "virtual cable"})
    if (n.find(mark) != std::string::npos) return true;
  return false;
}

bool is_huygensync_output(const Endpoint& e) {
  std::string n;
  for (const char c : e.name) n += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return n.find("huygensync") != std::string::npos;
}

std::optional<std::string> choose_spare(const std::vector<Endpoint>& endpoints, std::string_view default_id) {
  const auto usable = [&](const Endpoint& e) { return !e.id.empty() && e.id != default_id && !e.bluetooth; };
  // HuygenSync's own output first: it also tells players the speakers' delay.
  for (const auto& e : endpoints)
    if (usable(e) && is_huygensync_output(e)) return e.id;
  for (const auto& e : endpoints)
    if (usable(e) && is_virtual_cable(e)) return e.id;
  return std::nullopt;
}

const std::vector<ExclusiveFormat>& exclusive_formats() {
  using timeline::SampleFormat;
  static const std::vector<ExclusiveFormat> f{
      {true, 32, 32, SampleFormat::kF32},
      {false, 32, 32, SampleFormat::kS32},
      {false, 32, 24, SampleFormat::kS32},  // high-aligned 24 in 32: full 32-bit samples
      {false, 16, 16, SampleFormat::kS16},
  };
  return f;
}

}  // namespace huysync::backends::wasapi
