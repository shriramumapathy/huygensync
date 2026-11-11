#include "huysync/timeline/timeline_ring.hpp"

#include <algorithm>
#include <bit>

namespace huysync::timeline {

TimelineRing::TimelineRing(Frames capacity, std::uint32_t channels)
    : capacity_(std::bit_ceil(static_cast<std::size_t>(std::max<std::int64_t>(capacity.count(), 2)))),
      mask_(capacity_ - 1),
      channels_(channels == 0 ? 1 : channels),
      data_(std::make_unique<std::atomic<float>[]>(capacity_ * channels_)) {}

void TimelineRing::store_frames(std::int64_t pos, const float* src, std::int64_t frames) noexcept {
  const auto cap = static_cast<std::int64_t>(capacity_);
  if (frames > cap) {  // only the newest `cap` frames survive
    if (src != nullptr) src += (frames - cap) * channels_;
    pos += frames - cap;
    frames = cap;
  }
  const std::int64_t end = pos + frames;
  // Announce the overwrite before touching data so readers of the old frames can detect it.
  // Release on each sample orders this announcement before the sample (no fences: TSan cannot model them).
  reserve_.store(end, std::memory_order_relaxed);
  for (std::int64_t p = pos; p < end; ++p) {
    std::atomic<float>* slot = &data_[(static_cast<std::size_t>(p) & mask_) * channels_];
    for (std::uint32_t c = 0; c < channels_; ++c) {
      slot[c].store(src != nullptr ? *src++ : 0.0F, std::memory_order_release);
    }
  }
  write_.store(end, std::memory_order_release);
}

void TimelineRing::write(std::span<const float> interleaved) noexcept {
  const auto frames = static_cast<std::int64_t>(interleaved.size() / channels_);
  const std::int64_t pos = write_.load(std::memory_order_relaxed);
  store_frames(pos, interleaved.data(), frames);
}

void TimelineRing::write_silence(Frames n) noexcept {
  if (n.count() <= 0) return;
  store_frames(write_.load(std::memory_order_relaxed), nullptr, n.count());
}

void TimelineRing::skip_to(TimelinePos pos) noexcept {
  const std::int64_t cur = write_.load(std::memory_order_relaxed);
  if (pos.value() > cur) write_silence(Frames{pos.value() - cur});
}

TimelinePos TimelineRing::write_position() const noexcept {
  return TimelinePos{write_.load(std::memory_order_acquire)};
}

TimelineRing::ReadResult TimelineRing::read(TimelinePos from, std::span<float> out) const noexcept {
  ReadResult result;
  const auto frames = static_cast<std::int64_t>(out.size() / channels_);
  const std::int64_t written = write_.load(std::memory_order_acquire);
  const std::int64_t start = from.value();
  const std::int64_t end = start + frames;
  const auto cap = static_cast<std::int64_t>(capacity_);

  // Copy everything in [max(start,0), min(end, written)); the rest is silence.
  const std::int64_t lo = std::max<std::int64_t>(start, 0);
  const std::int64_t hi = std::min(end, written);
  std::fill(out.begin(), out.end(), 0.0F);
  for (std::int64_t p = lo; p < hi; ++p) {
    const std::atomic<float>* slot = &data_[(static_cast<std::size_t>(p) & mask_) * channels_];
    float* dst = &out[static_cast<std::size_t>(p - start) * channels_];
    for (std::uint32_t c = 0; c < channels_; ++c) dst[c] = slot[c].load(std::memory_order_acquire);
  }
  const std::int64_t reserved = reserve_.load(std::memory_order_relaxed);
  // Any frame below reserved - cap may have been overwritten while (or before) we copied it.
  const std::int64_t oldest_valid = reserved - cap;
  if (lo < hi && lo < oldest_valid) {
    result.overrun = true;
    std::fill(out.begin(), out.end(), 0.0F);
    result.frames_available = 0;
    return result;
  }
  // Frames before 0 count as available silence; frames at or beyond `written` do not.
  result.frames_available = std::clamp<std::int64_t>(written - start, 0, frames);
  return result;
}

TimelineRing::ReadResult TimelineReader::read(std::span<float> out) noexcept {
  const auto r = ring_->read(pos_, out);
  pos_ += Frames{static_cast<std::int64_t>(out.size() / ring_->channels())};
  return r;
}

}  // namespace huysync::timeline
