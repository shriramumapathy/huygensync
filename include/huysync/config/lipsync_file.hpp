// LipsyncFile: the lip-sync figure as a small file the mpv and VLC add-ons read
// ($XDG_RUNTIME_DIR/huysync/lipsync.json: {"schema": 1, "latency_ms": 243.0}). Written whole (the Store
// replaces files atomically), so a reader never sees half of it, and removed when the daemon stops, so
// a player is never told a figure that no longer holds.
// Thread-safety: as the Store; report() from one thread at a time.
#pragma once

#include "huysync/config/store.hpp"
#include "huysync/source/latency_reporter.hpp"

namespace huysync::config {

inline constexpr const char* kLipsyncKey = "lipsync.json";

class LipsyncFile final : public source::LatencyReporter {
 public:
  explicit LipsyncFile(Store& runtime) : store_(runtime) {}
  ~LipsyncFile() override { clear(); }
  LipsyncFile(const LipsyncFile&) = delete;
  LipsyncFile& operator=(const LipsyncFile&) = delete;

  void report(Duration latency) override;
  // Removes the file if this object wrote it.
  void clear();

 private:
  Store& store_;
  bool written_ = false;
};

// The text written for `latency`.
std::string lipsync_json(Duration latency);

}  // namespace huysync::config
