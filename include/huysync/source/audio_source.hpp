// AudioSource: anything that produces audio for the timeline.
// Contract: info() declares the byte format the source delivers. read() returns any number of bytes, not
// necessarily whole frames; the ingest worker reassembles frames across calls (finding 13). A live source
// has its own clock; a pulled source delivers as fast as it is asked. end_of_stream marks a finished file.
// Thread-safety: read() is called by the ingest thread only; interrupt() may be called from any thread.
// Real-time safety: read() may block on the source up to `timeout`, which is the one wait the ingest thread
// is allowed.
#pragma once

#include <cstddef>
#include <span>
#include <string>

#include "huysync/timeline/audio_format.hpp"
#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::source {

enum class SourceClock : std::uint8_t { kPulled, kLive };

struct SourceInfo {
  std::string name;
  timeline::AudioFormat format;
  SourceClock clock = SourceClock::kPulled;
};

struct SourceRead {
  std::size_t bytes = 0;
  bool end_of_stream = false;
};

class AudioSource {
 public:
  virtual ~AudioSource() = default;
  [[nodiscard]] virtual const SourceInfo& info() const noexcept = 0;
  virtual Result<SourceRead> read(std::span<std::byte> dst, Duration timeout) = 0;
  virtual void interrupt() noexcept {}
};

}  // namespace huysync::source
