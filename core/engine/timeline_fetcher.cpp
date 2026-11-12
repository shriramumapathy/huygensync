#include "timeline_fetcher.hpp"

#include <algorithm>

namespace huysync::engine::detail {

TimelineFetcher::TimelineFetcher(const timeline::TimelineRing& ring, std::int64_t crossfade_frames)
    : ring_(ring),
      fade_len_(std::max<std::int64_t>(crossfade_frames, 1)),
      old_(static_cast<std::size_t>(fade_len_) * 2) {}

void TimelineFetcher::start_at(std::int64_t pos) noexcept {
  next_ = pos;
  fade_left_ = 0;
}

void TimelineFetcher::seek(std::int64_t delta) noexcept {
  old_next_ = next_;
  next_ += delta;
  fade_left_ = fade_len_;
  fade_done_ = 0;
}

void TimelineFetcher::read_plain(std::int64_t pos, std::span<float> dst) noexcept {
  const auto r = ring_.read(TimelinePos{pos}, dst);
  const auto frames = static_cast<std::int64_t>(dst.size() / 2);
  if (r.overrun) ++overruns_;
  if (r.frames_available < frames) missing_ += static_cast<std::uint64_t>(frames - r.frames_available);
}

void TimelineFetcher::fetch(std::span<float> dst) noexcept {
  auto frames = static_cast<std::int64_t>(dst.size() / 2);
  std::size_t off = 0;
  while (fade_left_ > 0 && frames > 0) {
    const std::int64_t n = std::min(fade_left_, frames);
    const auto ns = static_cast<std::size_t>(n);
    std::span<float> out = dst.subspan(off, ns * 2);
    std::span<float> old{old_.data(), ns * 2};
    read_plain(old_next_, old);
    read_plain(next_, out);
    for (std::size_t i = 0; i < ns; ++i) {
      const float a = static_cast<float>(fade_done_ + static_cast<std::int64_t>(i) + 1) /
                      static_cast<float>(fade_len_);  // weight of the new stream
      out[2 * i] = (1.0F - a) * old[2 * i] + a * out[2 * i];
      out[2 * i + 1] = (1.0F - a) * old[2 * i + 1] + a * out[2 * i + 1];
    }
    old_next_ += n;
    next_ += n;
    fade_done_ += n;
    fade_left_ -= n;
    frames -= n;
    off += ns * 2;
  }
  if (frames > 0) {
    read_plain(next_, dst.subspan(off));
    next_ += frames;
  }
}

}  // namespace huysync::engine::detail
