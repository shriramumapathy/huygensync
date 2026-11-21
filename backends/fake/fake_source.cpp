#include "fake/fake_source.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace huysync::backends::fake {

float ramp_value(std::int64_t n) noexcept {
  const auto m = static_cast<double>(((n % 65536) + 65536) % 65536);
  return static_cast<float>(m / kRampPeriod - 0.5);
}

double ramp_position(float v) noexcept { return (static_cast<double>(v) + 0.5) * kRampPeriod; }

FakeSource::FakeSource(FakeSourceConfig config, util::Clock& clock)
    : config_(std::move(config)), clock_(clock) {
  info_.name = config_.name;
  info_.format = config_.format;
  info_.clock = config_.clock;
}

float FakeSource::sample(std::int64_t n) const noexcept {
  using Signal = FakeSourceConfig::Signal;
  switch (config_.signal) {
    case Signal::kSine:
      return config_.amplitude *
             static_cast<float>(std::sin(2.0 * std::numbers::pi * config_.frequency * static_cast<double>(n) /
                                         config_.format.rate.as_double()));
    case Signal::kRamp:
      return ramp_value(n);
    case Signal::kSilence:
      return 0.0F;
    case Signal::kImpulses: {
      const auto period = static_cast<std::int64_t>(config_.format.rate.hz());
      return n % period == 0 ? config_.amplitude : 0.0F;
    }
    case Signal::kNoise: {
      // A hash of the frame number (splitmix64): the same noise for the same frame, with no state.
      std::uint64_t z = static_cast<std::uint64_t>(n) + 0x9E3779B97F4A7C15ULL;
      z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
      z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
      z ^= z >> 31U;
      const double u = static_cast<double>(z >> 11U) * 0x1.0p-53;  // [0, 1)
      return config_.amplitude * static_cast<float>(2.0 * u - 1.0);
    }
  }
  return 0.0F;
}

std::int64_t FakeSource::available_frames(TimePoint now) const noexcept {
  if (config_.clock == source::SourceClock::kPulled) return std::numeric_limits<std::int64_t>::max() / 4;
  Duration elapsed = now - *start_;
  for (const auto& [a, b] : config_.stalls) {  // a stalled sender delivers its backlog afterwards
    if (now >= a && now < b) elapsed = a - *start_;
  }
  const double rate = config_.format.rate.as_double() * (1.0 + config_.ppm * 1e-6);
  auto total = static_cast<std::int64_t>(std::floor(to_seconds(elapsed) * rate + 1e-6));
  if (config_.burst > Duration{0}) {
    const auto chunk = std::max<std::int64_t>(1, std::llround(to_seconds(config_.burst) * rate));
    total = (total / chunk) * chunk;
  }
  return total - produced_;
}

Result<source::SourceRead> FakeSource::read(std::span<std::byte> dst, Duration /*timeout*/) {
  const TimePoint now = clock_.now();
  if (!start_) start_ = now;
  source::SourceRead r;
  const std::size_t bpf = config_.format.bytes_per_frame();
  const std::size_t limit =
      config_.max_bytes_per_read == 0 ? dst.size() : std::min(dst.size(), config_.max_bytes_per_read);
  // Generate whole frames into pending_ as needed, then hand out bytes in whatever size was asked.
  if (pending_off_ >= pending_.size()) {
    pending_.clear();
    pending_off_ = 0;
    std::int64_t frames =
        std::min<std::int64_t>(available_frames(now), static_cast<std::int64_t>(dst.size() / bpf + 1));
    if (config_.total_frames) frames = std::min(frames, *config_.total_frames - produced_);
    frames = std::max<std::int64_t>(frames, 0);
    const auto ch = config_.format.channels;
    scratch_.resize(static_cast<std::size_t>(frames) * ch);
    for (std::int64_t i = 0; i < frames; ++i) {
      const float v = sample(produced_ + i);
      for (std::uint32_t c = 0; c < ch; ++c) scratch_[static_cast<std::size_t>(i) * ch + c] = v;
    }
    pending_.resize(static_cast<std::size_t>(frames) * bpf);
    timeline::from_float(scratch_, config_.format.sample, pending_);
    produced_ += frames;
  }
  const std::size_t n = std::min(limit, pending_.size() - pending_off_);
  std::copy_n(pending_.begin() + static_cast<std::ptrdiff_t>(pending_off_), n, dst.begin());
  pending_off_ += n;
  r.bytes = n;
  r.end_of_stream =
      config_.total_frames && produced_ >= *config_.total_frames && pending_off_ >= pending_.size();
  return r;
}

}  // namespace huysync::backends::fake
