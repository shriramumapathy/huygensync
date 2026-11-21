#include "phone_mic.hpp"

#include <algorithm>
#include <cmath>

#include "webaudio.hpp"

namespace huysync::backends::webaudio {
namespace {

constexpr double kNsPerFrame = 1e9 / kMicRate;
constexpr double kMaxDrift = 500e-6;
constexpr std::int64_t kGapNs = 50'000'000;

}  // namespace

std::string pack_mic(std::int64_t first_ns, std::span<const float> mono) {
  std::string out = "HMIC";
  out += static_cast<char>(1);
  out += static_cast<char>(1);
  out += std::string(2, '\0');
  for (int i = 0; i < 8; ++i)
    out += static_cast<char>((static_cast<std::uint64_t>(first_ns) >> (8 * i)) & 0xFF);
  out.reserve(kMicHeaderBytes + mono.size() * 2);
  for (const float v : mono) {
    const float c = std::isfinite(v) ? std::clamp(v, -1.0F, 1.0F) : 0.0F;
    const auto s = static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lrint(c * 32767.0F)));
    out += static_cast<char>(s & 0xFF);
    out += static_cast<char>(s >> 8);
  }
  return out;
}

std::optional<MicBlock> parse_mic(std::string_view b) {
  if (b.size() < kMicHeaderBytes || (b.size() - kMicHeaderBytes) % 2 != 0) return std::nullopt;
  if (b.substr(0, 4) != "HMIC" || b[4] != 1 || b[5] != 1) return std::nullopt;
  const std::size_t frames = (b.size() - kMicHeaderBytes) / 2;
  if (frames == 0 || frames > 48000) return std::nullopt;  // at most a second in one block
  std::uint64_t t = 0;
  for (std::size_t i = 0; i < 8; ++i)
    t |= static_cast<std::uint64_t>(static_cast<unsigned char>(b[8 + i])) << (8 * i);
  MicBlock m;
  m.first_ns = static_cast<std::int64_t>(t);
  if (m.first_ns <= 0) return std::nullopt;
  m.samples.resize(frames);
  for (std::size_t i = 0; i < frames; ++i) {
    const auto lo = static_cast<unsigned char>(b[kMicHeaderBytes + 2 * i]);
    const auto hi = static_cast<unsigned char>(b[kMicHeaderBytes + 2 * i + 1]);
    m.samples[i] =
        static_cast<float>(static_cast<std::int16_t>(static_cast<std::uint16_t>(lo | (hi << 8)))) / 32767.0F;
  }
  return m;
}

// ---- MicFeed ----

void MicFeed::Fit::add(double frame, std::int64_t ns) {
  if (n == 0) origin_ns = ns - static_cast<std::int64_t>(std::llround(frame * kNsPerFrame));
  // The residual against the nominal rate, in ns: small numbers, so the sums stay precise.
  const double r = static_cast<double>(ns - origin_ns) - frame * kNsPerFrame;
  n += 1;
  sx += frame;
  sy += r;
  sxx += frame * frame;
  sxy += frame * r;
}

std::pair<double, double> MicFeed::Fit::coefficients() const {
  const double var = n * sxx - sx * sx;
  if (n >= 3 && var > n * n * kMicRate * kMicRate / 12.0) {  // the points span about a second or more
    const double d = std::clamp((n * sxy - sx * sy) / var, -kMaxDrift * kNsPerFrame, kMaxDrift * kNsPerFrame);
    return {(sy - d * sx) / n, d};
  }
  return {n > 0 ? sy / n : 0.0, 0.0};
}

double MicFeed::Fit::at(double frame) const {
  const auto [c, d] = coefficients();
  return frame * (kNsPerFrame + d) + c;
}

double MicFeed::Fit::frame_at(double ns) const {
  const auto [c, d] = coefficients();
  return (ns - c) / (kNsPerFrame + d);
}

MicFeed::MicFeed(util::Clock& clock) : clock_(clock), waiter_(clock.make_waiter()) {}

void MicFeed::on_text(std::string_view message, std::string& reply) {
  reply.clear();
  if (auto p = pong(message, clock_.now().time_since_epoch().count())) reply = std::move(*p);
}

void MicFeed::on_binary(std::string_view message) {
  auto m = parse_mic(message);
  if (!m) return;
  {
    const std::lock_guard lock(mutex_);
    if (samples_.size() + m->samples.size() > kMicMaxFrames) return;  // nobody is reading: drop, never grow
    const double off =
        static_cast<double>(m->first_ns - fit_.origin_ns) - fit_.at(static_cast<double>(received_));
    if (fit_.n > 0 && std::abs(off) > static_cast<double>(kGapNs)) {
      if (reading_) {
        broken_ = true;
      } else {  // not being read yet: start again from here
        fit_ = Fit{};
        samples_.clear();
        base_ = received_ = 0;
      }
    }
    if (!broken_) {
      fit_.add(static_cast<double>(received_), m->first_ns);
      samples_.insert(samples_.end(), m->samples.begin(), m->samples.end());
      received_ += static_cast<std::int64_t>(m->samples.size());
    }
  }
  waiter_->notify();
}

void MicFeed::closed() {
  {
    const std::lock_guard lock(mutex_);
    connected_ = false;
  }
  waiter_->notify();
}

bool MicFeed::connected() const {
  const std::lock_guard lock(mutex_);
  return connected_;
}

void MicFeed::discard() {
  const std::lock_guard lock(mutex_);
  base_ = received_;
  samples_.clear();
  reading_ = false;
  broken_ = false;
  produced_ = 0;
}

Result<device::CaptureChunk> MicFeed::read(std::span<float> out, Duration timeout) {
  const TimePoint deadline = clock_.now() + timeout;
  for (;;) {
    {
      const std::lock_guard lock(mutex_);
      if (broken_) return Error{ErrorCode::kIo, "the phone's recording had a gap"};
      if (!reading_ && !samples_.empty()) {
        reading_ = true;
        start_ = fit_.at(static_cast<double>(base_));
        produced_ = 0;
      }
      std::size_t n = 0;
      double x = 0;
      while (reading_ && n < out.size()) {
        // The phone's frame that was captured at this output sample's time on our clock.
        x = std::max(fit_.frame_at(start_ + static_cast<double>(produced_ + static_cast<std::int64_t>(n)) *
                                                kNsPerFrame),
                     static_cast<double>(base_));
        const auto i = static_cast<std::int64_t>(std::floor(x));
        if (i + 1 >= received_) break;
        const double f = x - static_cast<double>(i);
        const auto at = static_cast<std::size_t>(i - base_);
        out[n++] = static_cast<float>((1.0 - f) * samples_[at] + f * samples_[at + 1]);
      }
      if (n > 0) {
        device::CaptureChunk chunk;
        chunk.frames = n;
        chunk.first_frame_time =
            TimePoint{Duration{fit_.origin_ns + static_cast<std::int64_t>(std::llround(
                                                    start_ + static_cast<double>(produced_) * kNsPerFrame))}};
        produced_ += static_cast<std::int64_t>(n);
        // Keep a millisecond behind the read position: later points may move the line a little.
        const auto keep_from = std::max(base_, static_cast<std::int64_t>(std::floor(x)) - 48);
        samples_.erase(samples_.begin(), samples_.begin() + (keep_from - base_));
        base_ = keep_from;
        return chunk;
      }
      if (!connected_) return Error{ErrorCode::kDisconnected, "the phone stopped listening"};
    }
    const TimePoint now = clock_.now();
    if (now >= deadline) return device::CaptureChunk{0, now};
    waiter_->wait_until(deadline);
  }
}

// ---- PhoneMics ----

namespace {

class PhoneMicDevice final : public device::CaptureDevice {
 public:
  explicit PhoneMicDevice(std::shared_ptr<MicFeed> feed) : feed_(std::move(feed)) {
    info_.id = DeviceId{"phone-mic"};
    info_.kind = device::DeviceKind::kVirtual;
    info_.name = "The phone's microphone";
    info_.rates = {static_cast<std::uint32_t>(kMicRate)};
  }
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }
  Result<device::StreamFormat> open(const device::StreamRequest& request) override {
    (void)request;
    if (!feed_->connected()) return Error{ErrorCode::kDisconnected, "the phone stopped listening"};
    feed_->discard();
    device::StreamFormat f;
    f.rate = SampleRate{static_cast<std::uint32_t>(kMicRate)};
    f.channels = 1;
    f.sample = timeline::SampleFormat::kF32;
    return f;
  }
  Result<device::CaptureChunk> read(std::span<float> out, Duration timeout) override {
    return feed_->read(out, timeout);
  }
  void close() override {}

 private:
  std::shared_ptr<MicFeed> feed_;
  device::DeviceInfo info_;
};

}  // namespace

std::shared_ptr<MicFeed> PhoneMics::attach() {
  auto feed = std::make_shared<MicFeed>(clock_);
  std::shared_ptr<MicFeed> old;
  {
    const std::lock_guard lock(mutex_);
    old = current_.lock();
    current_ = feed;
  }
  if (old) old->closed();  // one phone listens at a time: the newest
  return feed;
}

Result<std::unique_ptr<device::CaptureDevice>> PhoneMics::open() {
  const std::lock_guard lock(mutex_);
  auto feed = current_.lock();
  if (!feed || !feed->connected())
    return Error{ErrorCode::kUnavailable,
                 "no phone is listening: open \"Measure from here\" on a paired phone"};
  return std::unique_ptr<device::CaptureDevice>(std::make_unique<PhoneMicDevice>(std::move(feed)));
}

bool PhoneMics::listening() const {
  const std::lock_guard lock(mutex_);
  const auto feed = current_.lock();
  return feed && feed->connected();
}

}  // namespace huysync::backends::webaudio
