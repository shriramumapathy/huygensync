// Internal: feeds an OutputChain from the timeline ring. A seek crossfades from the old stream position to
// the new one, at the input of the chain, so a hard resync never clicks and no frame passes the EQ twice.
// Thread-safety: owned by one output thread. Real-time safe; buffers are allocated in the constructor.
#pragma once

#include <cstdint>
#include <vector>

#include "huysync/dsp/output_chain.hpp"
#include "huysync/timeline/timeline_ring.hpp"

namespace huysync::engine::detail {

class TimelineFetcher final : public dsp::InputFetcher {
 public:
  TimelineFetcher(const timeline::TimelineRing& ring, std::int64_t crossfade_frames);

  void start_at(std::int64_t pos) noexcept;            // HUYSYNC_RT
  void seek(std::int64_t delta) noexcept;              // HUYSYNC_RT
  void fetch(std::span<float> dst) noexcept override;  // HUYSYNC_RT

  [[nodiscard]] std::int64_t next() const noexcept { return next_; }
  [[nodiscard]] std::uint64_t overruns() const noexcept { return overruns_; }
  [[nodiscard]] std::uint64_t missing_frames() const noexcept { return missing_; }

 private:
  void read_plain(std::int64_t pos, std::span<float> dst) noexcept;

  const timeline::TimelineRing& ring_;
  std::int64_t fade_len_;
  std::vector<float> old_;  // fade_len_ frames
  std::int64_t next_ = 0;
  std::int64_t old_next_ = 0;
  std::int64_t fade_done_ = 0;
  std::int64_t fade_left_ = 0;
  std::uint64_t overruns_ = 0;
  std::uint64_t missing_ = 0;
};

}  // namespace huysync::engine::detail
