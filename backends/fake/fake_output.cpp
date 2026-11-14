#include "fake/fake_output.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace huysync::backends::fake {

namespace {
constexpr std::int64_t kOpenEnd = std::numeric_limits<std::int64_t>::max();
}

FakeOutput::FakeOutput(FakeOutputConfig config, util::Clock& clock)
    : config_(std::move(config)),
      probe_(config_.probe ? config_.probe : std::make_shared<FakeOutputProbe>()),
      clock_(clock),
      rate_(config_.native_rate * (1.0 + config_.ppm * 1e-6)),
      waiter_(clock.make_waiter()),
      rng_(config_.seed),
      history_(static_cast<std::size_t>(kHistory) * 2, 0.0F) {
  if (config_.info.rates.empty())
    config_.info.rates.push_back(static_cast<std::uint32_t>(config_.native_rate));
  segments_.reserve(4096);
}

FakeOutput::~FakeOutput() { probe_->destroyed.store(true); }

void FakeOutput::note_call() noexcept {
  if (!open_.load(std::memory_order_relaxed)) probe_->calls_after_close.fetch_add(1);
}

Result<device::StreamFormat> FakeOutput::open(const device::StreamRequest& request) {
  const TimePoint now = clock_.now();
  if (config_.fail_open) return Error{ErrorCode::kUnavailable, "fake device refuses to open"};
  if (disconnected_.load(std::memory_order_acquire)) {
    if (!config_.reconnect_at || now < *config_.reconnect_at) {
      return Error{ErrorCode::kUnavailable, "fake device is disconnected"};
    }
    disconnected_.store(false, std::memory_order_release);
    config_.disconnect_at.reset();
  }
  std::unique_lock<std::mutex> lock(log_mutex_, std::defer_lock);
  if (config_.shared_log) lock.lock();
  if (running_) stop_running(seconds(now), lifetime_base_ + consumed_);
  lifetime_base_ += written_;
  written_ = 0;
  consumed_ = 0;
  running_ = false;
  last_wait_ready_ = false;
  pending_jitter_s_ = -1.0;
  const std::int64_t target =
      std::max<std::int64_t>(1, std::llround(to_seconds(request.buffer_target) * config_.native_rate));
  const std::int64_t period =
      std::max<std::int64_t>(1, std::llround(to_seconds(request.period) * config_.native_rate));
  format_.rate = SampleRate{static_cast<std::uint32_t>(config_.native_rate)};
  format_.channels = 2;
  format_.sample = timeline::SampleFormat::kF32;
  format_.buffer_size = config_.buffer_size.count() > 0 ? config_.buffer_size : Frames{target * 4};
  format_.period_size = Frames{period};
  wake_threshold_ = std::max<std::int64_t>(0, target - period);
  open_.store(true, std::memory_order_relaxed);
  probe_->closed.store(false);
  opens_.fetch_add(1, std::memory_order_relaxed);
  return format_;
}

void FakeOutput::close() {
  std::unique_lock<std::mutex> lock(log_mutex_, std::defer_lock);
  if (config_.shared_log) lock.lock();
  if (running_) stop_running(seconds(clock_.now()), lifetime_base_ + consumed_);
  running_ = false;
  open_.store(false, std::memory_order_relaxed);
  probe_->closed.store(true);
}

void FakeOutput::interrupt() noexcept {
  interrupted_.store(true, std::memory_order_release);
  waiter_->notify();
}

void FakeOutput::stop_running(double /*at_s*/, std::int64_t consumed_lifetime) noexcept {
  if (!segments_.empty() && segments_.back().end_frame == kOpenEnd)
    segments_.back().end_frame = consumed_lifetime;
  running_ = false;
}

void FakeOutput::advance(TimePoint now) noexcept {
  std::unique_lock<std::mutex> lock(log_mutex_, std::defer_lock);
  if (config_.shared_log) lock.lock();
  double t = seconds(now);
  if (!running_) {
    const bool stalled_now =
        stalled_.load(std::memory_order_acquire) || (config_.stall_at && now >= *config_.stall_at);
    if (stalled_now && stalled_since_s_ < 0.0) stalled_since_s_ = t;
    if (!stalled_now) stalled_since_s_ = -1.0;
    return;
  }
  const bool stalled_now =
      stalled_.load(std::memory_order_acquire) || (config_.stall_at && now >= *config_.stall_at);
  if (!stalled_now && stalled_since_s_ >= 0.0) {  // un-stalled: consumption resumes where it froze
    run_start_s_ += t - stalled_since_s_;
    stalled_since_s_ = -1.0;
  }
  if (stalled_.load(std::memory_order_acquire) || (config_.stall_at && now >= *config_.stall_at)) {
    if (stalled_since_s_ < 0.0) {
      stalled_since_s_ =
          config_.stall_at && now >= *config_.stall_at ? std::min(t, seconds(*config_.stall_at)) : t;
    }
    t = stalled_since_s_;
  }
  // Scripted underrun: the device drops whatever is queued at that moment.
  while (next_underrun_ < config_.underrun_at.size() && now >= config_.underrun_at[next_underrun_]) {
    const double tu = seconds(config_.underrun_at[next_underrun_++]);
    const auto c = run_start_consumed_ + static_cast<std::int64_t>(std::floor((tu - run_start_s_) * rate_));
    consumed_ = std::clamp(c, consumed_, written_);
    lifetime_consumed_ = lifetime_base_ + consumed_;
    stop_running(tu, lifetime_base_ + consumed_);
    consumed_ = written_;  // the queue is gone
    xruns_.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  const auto c = run_start_consumed_ + static_cast<std::int64_t>(std::floor((t - run_start_s_) * rate_));
  if (c >= written_) {
    consumed_ = written_;
    lifetime_consumed_ = lifetime_base_ + consumed_;
    stop_running(run_start_s_ + static_cast<double>(written_ - run_start_consumed_) / rate_,
                 lifetime_base_ + consumed_);
    xruns_.fetch_add(1, std::memory_order_relaxed);
    return;
  }
  consumed_ = std::max(consumed_, c);
  lifetime_consumed_ = lifetime_base_ + consumed_;
}

double FakeOutput::ready_time_s() const noexcept {
  if (stalled_since_s_ >= 0.0) return std::numeric_limits<double>::infinity();
  if (!running_) return -std::numeric_limits<double>::infinity();
  // Queued falls to the threshold when consumed reaches written - threshold.
  const auto need = static_cast<double>(written_ - wake_threshold_ - run_start_consumed_);
  return run_start_s_ + need / rate_;
}

device::WaitResult FakeOutput::wait_writable(Duration timeout) {
  note_call();
  probe_->wait_calls.fetch_add(1, std::memory_order_relaxed);
  if (last_wait_ready_) probe_->idle_ready_waits.fetch_add(1, std::memory_order_relaxed);
  last_wait_ready_ = false;
  const TimePoint deadline = clock_.now() + timeout;
  for (;;) {
    if (interrupted_.exchange(false, std::memory_order_acq_rel)) return device::WaitResult::kInterrupted;
    const TimePoint now = clock_.now();
    if (disconnected_.load(std::memory_order_acquire) ||
        (config_.disconnect_at && now >= *config_.disconnect_at)) {
      disconnected_.store(true, std::memory_order_release);
      return device::WaitResult::kError;
    }
    advance(now);
    double ready = ready_time_s();
    if (std::isfinite(ready)) {
      if (pending_jitter_s_ < 0.0) pending_jitter_s_ = unit_(rng_) * to_seconds(config_.wake_jitter);
      ready += pending_jitter_s_;
    }
    if (seconds(now) >= ready) {
      pending_jitter_s_ = -1.0;
      last_wait_ready_ = true;
      return device::WaitResult::kReady;
    }
    if (now >= deadline) return device::WaitResult::kTimeout;
    const TimePoint wake =
        std::isfinite(ready) ? std::min(deadline, TimePoint{from_seconds(ready)} + Duration{1}) : deadline;
    waiter_->wait_until(wake);
  }
}

device::TimingSnapshot FakeOutput::timing() {
  note_call();
  const TimePoint now = clock_.now();
  advance(now);
  device::TimingSnapshot s;
  s.valid = open_.load(std::memory_order_relaxed);
  const std::int64_t g = std::max<std::int64_t>(config_.pointer_granularity, 1);
  const std::int64_t reported = (consumed_ / g) * g;
  s.frames_written = written_;
  // The graph delay sits after the buffer; like PipeWire, never report more queued than written.
  const std::int64_t fillable = written_ - reported;
  auto graph = static_cast<std::int64_t>(std::llround(to_seconds(config_.graph_delay) * rate_));
  if (config_.graph_delay_jitter > Duration{0}) {
    const double noise = (unit_(rng_) * 2.0 - 1.0) * to_seconds(config_.graph_delay_jitter);
    graph = std::max<std::int64_t>(graph + static_cast<std::int64_t>(std::llround(noise * rate_)), 0);
  }
  s.frames_queued = std::min(fillable + graph, written_);
  s.frames_fixed = s.frames_queued - std::min(fillable, s.frames_queued);
  const double jitter = (unit_(rng_) * 2.0 - 1.0) * to_seconds(config_.timestamp_jitter);
  s.timestamp = now + from_seconds(jitter);
  s.xruns = xruns_.load(std::memory_order_relaxed);
  return s;
}

Result<std::size_t> FakeOutput::write(std::span<const float> frames) {
  note_call();
  const TimePoint now = clock_.now();
  if (disconnected_.load(std::memory_order_acquire) ||
      (config_.disconnect_at && now >= *config_.disconnect_at)) {
    disconnected_.store(true, std::memory_order_release);
    return Error{ErrorCode::kDisconnected};
  }
  last_wait_ready_ = false;
  advance(now);
  std::unique_lock<std::mutex> lock(log_mutex_, std::defer_lock);
  if (config_.shared_log) lock.lock();
  const std::int64_t space = format_.buffer_size.count() - (written_ - consumed_);
  const std::int64_t n = std::min<std::int64_t>(static_cast<std::int64_t>(frames.size() / 2), space);
  for (std::int64_t i = 0; i < n; ++i) {
    const auto slot = static_cast<std::size_t>((lifetime_base_ + written_ + i) & (kHistory - 1));
    history_[2 * slot] = frames[static_cast<std::size_t>(2 * i)];
    history_[2 * slot + 1] = frames[static_cast<std::size_t>(2 * i + 1)];
  }
  written_ += n;
  if (!running_ && n > 0 && stalled_since_s_ < 0.0) {
    running_ = true;
    run_start_s_ = seconds(now);
    run_start_consumed_ = consumed_;
    if (segments_.size() < segments_.capacity()) {
      segments_.push_back(Segment{run_start_s_, lifetime_base_ + consumed_, kOpenEnd});
    }
  }
  return static_cast<std::size_t>(n);
}

std::optional<std::array<float, 2>> FakeOutput::sounding(TimePoint t) const {
  std::unique_lock<std::mutex> lock(log_mutex_, std::defer_lock);
  if (config_.shared_log) lock.lock();
  const double tc = to_seconds(t) - to_seconds(config_.downstream_latency) - to_seconds(config_.graph_delay);
  for (auto it = segments_.rbegin(); it != segments_.rend(); ++it) {
    if (tc < it->start_s) continue;
    const double f = static_cast<double>(it->first_frame) + (tc - it->start_s) * rate_;
    const std::int64_t end = std::min(it->end_frame, lifetime_consumed_);
    if (f + 1.0 >= static_cast<double>(end)) return std::nullopt;
    const auto i0 = static_cast<std::int64_t>(std::floor(f));
    if (lifetime_consumed_ - i0 >= kHistory - 1) return std::nullopt;
    const auto frac = static_cast<float>(f - static_cast<double>(i0));
    const auto s0 = static_cast<std::size_t>(i0 & (kHistory - 1));
    const auto s1 = static_cast<std::size_t>((i0 + 1) & (kHistory - 1));
    return std::array<float, 2>{history_[2 * s0] + frac * (history_[2 * s1] - history_[2 * s0]),
                                history_[2 * s0 + 1] + frac * (history_[2 * s1 + 1] - history_[2 * s0 + 1])};
  }
  return std::nullopt;
}

std::vector<float> FakeOutput::played_since(TimePoint from, std::size_t max_frames) const {
  std::vector<float> out;
  const double step = 1.0 / rate_;
  for (std::size_t i = 0; i < max_frames; ++i) {
    const auto s = sounding(from + from_seconds(static_cast<double>(i) * step));
    out.push_back(s ? (*s)[0] : 0.0F);
  }
  return out;
}

}  // namespace huysync::backends::fake
