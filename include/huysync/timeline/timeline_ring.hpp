// TimelineRing: the master timeline buffer. One writer (ingest), any number of readers (outputs).
// Contract: frames are addressed by absolute TimelinePos. The writer never waits and never drops audio for
// a slow reader; a reader that asks for frames that have already been overwritten gets kOverrun and
// silence, and only that reader is affected (finding 14). Positions before 0 read as silence (finding 15).
// Frames not written yet read as silence and are reported through `frames_available`.
// Thread-safety: one writer thread; any number of reader threads, each with its own position. Samples are
// stored as atomics and validated sequence-lock style, so there is no data race.
// Real-time safe: write, write_silence, read. Allocation happens only in the constructor.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <span>

#include "huysync/util/types.hpp"

namespace huysync::timeline {

class TimelineRing {
 public:
  // `capacity` is rounded up to a power of two frames.
  TimelineRing(Frames capacity, std::uint32_t channels);
  TimelineRing(const TimelineRing&) = delete;
  TimelineRing& operator=(const TimelineRing&) = delete;

  [[nodiscard]] Frames capacity() const noexcept { return Frames{static_cast<std::int64_t>(capacity_)}; }
  [[nodiscard]] std::uint32_t channels() const noexcept { return channels_; }

  // --- writer --------------------------------------------------------------------------------
  // Appends interleaved frames (size must be a multiple of channels()). HUYSYNC_RT
  void write(std::span<const float> interleaved) noexcept;
  // Appends `n` frames of silence. HUYSYNC_RT
  void write_silence(Frames n) noexcept;
  // Moves the write position forward to `pos`, filling the gap with silence. HUYSYNC_RT
  void skip_to(TimelinePos pos) noexcept;
  // One past the last frame written. Readable from any thread.
  [[nodiscard]] TimelinePos write_position() const noexcept;

  // --- readers -------------------------------------------------------------------------------
  struct ReadResult {
    bool overrun = false;               // some requested frames were already overwritten
    std::int64_t frames_available = 0;  // frames that held real (written) data, from the start of the request
  };
  // Copies frames [from, from + out.size()/channels) into `out`. HUYSYNC_RT
  ReadResult read(TimelinePos from, std::span<float> out) const noexcept;

 private:
  void store_frames(std::int64_t pos, const float* src, std::int64_t frames) noexcept;

  std::size_t capacity_;
  std::size_t mask_;
  std::uint32_t channels_;
  std::unique_ptr<std::atomic<float>[]> data_;
  alignas(64) std::atomic<std::int64_t> reserve_{0};  // end of the region being written
  alignas(64) std::atomic<std::int64_t> write_{0};    // end of the region fully written
};

// A reader's own cursor into a ring. Owned by exactly one thread.
class TimelineReader {
 public:
  TimelineReader(const TimelineRing& ring, TimelinePos start) noexcept : ring_(&ring), pos_(start) {}
  // Reads the next frames and advances. HUYSYNC_RT
  TimelineRing::ReadResult read(std::span<float> out) noexcept;
  [[nodiscard]] TimelinePos position() const noexcept { return pos_; }
  void seek(TimelinePos pos) noexcept { pos_ = pos; }

 private:
  const TimelineRing* ring_;
  TimelinePos pos_;
};

}  // namespace huysync::timeline
