// Importer for the proof of concept's bluealsa_offsets.cache.
// The PoC kept one offset per Bluetooth address, in milliseconds, normalised so the fastest speaker of
// that session was 0. Accepted line forms: "AA:BB:CC:DD:EE:FF 123.4", "AA:..:FF=123.4", "AA:..:FF,123.4";
// blank lines and lines starting with '#' are ignored. Bad lines are reported and skipped, never guessed.
// The values are relative, so they are imported as latencies with a wide uncertainty (source "imported")
// that any real measurement overrides.
// Thread-safety: pure functions.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "huysync/config/device_database.hpp"

namespace huysync::config {

struct LegacyOffset {
  DeviceId address;
  double offset_ms = 0.0;
};

struct LegacyParse {
  std::vector<LegacyOffset> offsets;
  std::vector<std::string> rejected_lines;  // "line N: reason"
};

LegacyParse parse_legacy_offsets(std::string_view text);
// Writes every parsed offset into the database. Returns how many were imported.
Result<std::size_t> import_legacy_offsets(std::string_view text, DeviceDatabase& db);

inline constexpr double kImportedStddevMs = 50.0;

}  // namespace huysync::config
