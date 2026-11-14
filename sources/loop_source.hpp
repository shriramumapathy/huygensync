// LoopSource: plays a pulled source again from the start each time it ends, without a gap.
// The source cannot be rewound through AudioSource, so it is opened again through the function given;
// the format must stay the same. The stream ends for good when reopening fails, when the format changed,
// or when the reopened source is empty (so an empty file cannot spin).
// Thread-safety: read() from the ingest thread only. Not real-time safe (opens a file), like the file
// sources it wraps.
#pragma once

#include <functional>
#include <memory>

#include "huysync/source/audio_source.hpp"

namespace huysync::sources {

class LoopSource final : public source::AudioSource {
 public:
  using Reopen = std::function<Result<std::unique_ptr<source::AudioSource>>()>;

  LoopSource(std::unique_ptr<source::AudioSource> first, Reopen reopen);
  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;

 private:
  bool restart();

  std::unique_ptr<source::AudioSource> current_;
  Reopen reopen_;
  source::SourceInfo info_;
  bool fresh_ = true;  // nothing delivered yet from the current pass
};

}  // namespace huysync::sources
