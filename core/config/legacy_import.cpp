#include "huysync/config/legacy_import.hpp"

#include <charconv>
#include <cmath>

#include "huysync/device/bluetooth_manager.hpp"

namespace huysync::config {
namespace {

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
  return s;
}

}  // namespace

LegacyParse parse_legacy_offsets(std::string_view text) {
  LegacyParse out;
  std::size_t line_no = 0;
  while (!text.empty()) {
    const auto nl = text.find('\n');
    std::string_view line = trim(text.substr(0, nl));
    text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
    ++line_no;
    if (line.empty() || line.front() == '#') continue;
    auto reject = [&](const char* why) {
      out.rejected_lines.push_back("line " + std::to_string(line_no) + ": " + why);
    };
    if (line.size() < 18) {
      reject("too short");
      continue;
    }
    const std::string_view addr = line.substr(0, 17);
    if (!device::is_valid_bluetooth_address(addr)) {
      reject("not a Bluetooth address");
      continue;
    }
    std::string_view rest = line.substr(17);
    if (rest.front() != ' ' && rest.front() != '\t' && rest.front() != '=' && rest.front() != ',') {
      reject("missing separator");
      continue;
    }
    rest = trim(rest.substr(1));
    double v = 0.0;
    const auto [ptr, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), v);
    if (ec != std::errc{} || ptr != rest.data() + rest.size() || !std::isfinite(v)) {
      reject("offset is not a number");
      continue;
    }
    if (v < 0.0 || v > to_ms(huysync::sync::kMaxDownstreamLatency)) {
      reject("offset out of range");
      continue;
    }
    std::string upper(addr);
    for (char& c : upper) c = static_cast<char>(c >= 'a' && c <= 'f' ? c - 32 : c);
    out.offsets.push_back(LegacyOffset{DeviceId{upper}, v});
  }
  return out;
}

Result<std::size_t> import_legacy_offsets(std::string_view text, DeviceDatabase& db) {
  const auto parsed = parse_legacy_offsets(text);
  std::size_t n = 0;
  for (const auto& o : parsed.offsets) {
    // Never replace a better source with an imported guess.
    if (const auto existing = db.best(o.address); existing && existing->source != "imported") continue;
    LatencyRecord r;
    r.latency_ms = o.offset_ms;
    r.stddev_ms = kImportedStddevMs;
    r.source = "imported";
    if (auto s = db.put(o.address, r); !s) return s.error();
    ++n;
  }
  return n;
}

}  // namespace huysync::config
