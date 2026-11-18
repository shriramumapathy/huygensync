#include "huysync/config/lipsync_file.hpp"

#include <cmath>
#include <cstdio>

namespace huysync::config {

std::string lipsync_json(Duration latency) {
  // One decimal of a millisecond is finer than any player's delay setting.
  char buf[64];
  std::snprintf(buf, sizeof(buf), "{\"schema\": 1, \"latency_ms\": %.1f}\n", std::max(0.0, to_ms(latency)));
  return buf;
}

void LipsyncFile::report(Duration latency) {
  // A failed write leaves the add-ons with the last figure; the next change tries again.
  if (store_.write(kLipsyncKey, lipsync_json(latency))) written_ = true;
}

void LipsyncFile::clear() {
  if (!written_) return;  // never remove a file this object did not write
  (void)store_.remove(kLipsyncKey);
  written_ = false;
}

}  // namespace huysync::config
