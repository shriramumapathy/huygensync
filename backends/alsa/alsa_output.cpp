#include "alsa_output.hpp"

#include <atomic>
#include <vector>

#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include "alsa_logic.hpp"
#include "alsa_pcm.hpp"
#include "posix/unique_fd.hpp"

namespace huysync::backends::alsa {
namespace {

using detail::PcmPtr;

TimePoint from_htstamp(const snd_htimestamp_t& ts) {
  return TimePoint{std::chrono::seconds(ts.tv_sec) + std::chrono::nanoseconds(ts.tv_nsec)};
}

// Shared by playback and capture: poll the PCM's descriptors plus an eventfd for interrupt().
class Poller {
 public:
  Status attach(snd_pcm_t* pcm) {
    const int n = snd_pcm_poll_descriptors_count(pcm);
    if (n <= 0) return Error{ErrorCode::kIo, "ALSA: no poll descriptors"};
    fds_.assign(static_cast<std::size_t>(n) + 1, pollfd{});
    snd_pcm_poll_descriptors(pcm, fds_.data(), static_cast<unsigned>(n));
    if (!wake_.valid()) wake_.reset(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
    fds_.back() = pollfd{wake_.get(), POLLIN, 0};
    return ok_status();
  }
  // HUYSYNC_RT
  device::WaitResult wait(snd_pcm_t* pcm, Duration timeout, unsigned short want) noexcept {
    for (auto& f : fds_) f.revents = 0;
    const auto ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count());
    const int r = ::poll(fds_.data(), fds_.size(), ms);
    if (r < 0) return errno == EINTR ? device::WaitResult::kTimeout : device::WaitResult::kError;
    if ((fds_.back().revents & POLLIN) != 0) {
      std::uint64_t v = 0;
      [[maybe_unused]] const auto x = ::read(wake_.get(), &v, sizeof(v));
      return device::WaitResult::kInterrupted;
    }
    if (r == 0) return device::WaitResult::kTimeout;
    unsigned short revents = 0;
    snd_pcm_poll_descriptors_revents(pcm, fds_.data(), static_cast<unsigned>(fds_.size() - 1), &revents);
    if ((revents & POLLERR) != 0)
      return device::WaitResult::kReady;  // the caller recovers the xrun on write/read
    return (revents & want) != 0 ? device::WaitResult::kReady : device::WaitResult::kTimeout;
  }
  void interrupt() noexcept {
    const std::uint64_t one = 1;
    if (wake_.valid()) [[maybe_unused]]
      const auto n = ::write(wake_.get(), &one, sizeof(one));
  }

 private:
  std::vector<pollfd> fds_;
  posix::UniqueFd wake_;
};

class AlsaOutput final : public device::OutputDevice {
 public:
  AlsaOutput(device::DeviceInfo info, std::string name, util::Clock& clock, std::string config)
      : info_(std::move(info)), name_(std::move(name)), config_(std::move(config)), clock_(clock) {}

  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }

  Result<device::StreamFormat> open(const device::StreamRequest& req) override {
    close();
    auto pcm = detail::open_pcm(name_, config_, SND_PCM_STREAM_PLAYBACK);
    if (!pcm) return pcm.error();
    auto n = detail::negotiate(pcm->get(), req, true);
    if (!n) return n.error();
    if (n->format.channels != 1 && n->format.channels != 2) {
      return Error{ErrorCode::kUnsupported, "ALSA: device takes neither mono nor stereo"};
    }
    if (auto s = poller_.attach(pcm->get()); !s) return s.error();
    format_ = n->format;
    mono_.assign(format_.channels == 1 ? static_cast<std::size_t>(format_.buffer_size.count()) : 0, 0.0F);
    conv_.assign(static_cast<std::size_t>(format_.buffer_size.count()) * format_.channels *
                     timeline::bytes_per_sample(format_.sample),
                 std::byte{0});
    written_ = 0;
    xruns_ = 0;
    pcm_ = std::move(pcm).value();
    // The engine always writes stereo; a mono device is fed the downmix (see write()).
    device::StreamFormat reported = format_;
    reported.channels = 2;
    return reported;
  }

  device::WaitResult wait_writable(Duration timeout) override {
    if (!pcm_) return device::WaitResult::kError;
    const auto state = snd_pcm_state(pcm_.get());
    if (state == SND_PCM_STATE_DISCONNECTED) return device::WaitResult::kError;
    if (state == SND_PCM_STATE_PREPARED || state == SND_PCM_STATE_SETUP) return device::WaitResult::kReady;
    return poller_.wait(pcm_.get(), timeout, POLLOUT);
  }

  device::TimingSnapshot timing() override {
    device::TimingSnapshot t;
    if (!pcm_) return t;
    snd_pcm_status_t* st = nullptr;
    snd_pcm_status_alloca(&st);
    if (snd_pcm_status(pcm_.get(), st) < 0) return t;
    snd_htimestamp_t ts{};
    snd_pcm_status_get_htstamp(st, &ts);
    t.valid = true;
    t.frames_written = written_;
    t.frames_queued = std::clamp<std::int64_t>(snd_pcm_status_get_delay(st), 0, written_);
    t.frames_fixed = fixed_frames(t.frames_queued, format_.buffer_size.count(),
                                  static_cast<std::int64_t>(snd_pcm_status_get_avail(st)));
    t.timestamp = (ts.tv_sec == 0 && ts.tv_nsec == 0) ? clock_.now() : from_htstamp(ts);
    if (snd_pcm_status_get_state(st) == SND_PCM_STATE_XRUN) recover(-EPIPE);
    t.xruns = xruns_;
    return t;
  }

  Result<std::size_t> write(std::span<const float> frames) override {
    if (!pcm_) return Error{ErrorCode::kDisconnected};
    const std::size_t n = std::min(frames.size() / 2, static_cast<std::size_t>(format_.buffer_size.count()));
    if (mono_.empty()) {
      timeline::from_float(frames.first(n * 2), format_.sample, conv_);
    } else {
      downmix_to_mono(frames.first(n * 2), mono_);
      timeline::from_float(std::span<const float>(mono_.data(), n), format_.sample, conv_);
    }
    for (int attempt = 0; attempt < 2; ++attempt) {
      const snd_pcm_sframes_t r = snd_pcm_writei(pcm_.get(), conv_.data(), n);
      if (r >= 0) {
        written_ += r;
        return static_cast<std::size_t>(r);
      }
      if (r == -EAGAIN) return std::size_t{0};
      if (!recover(static_cast<int>(r))) return Error{map_error(static_cast<int>(r))};
    }
    return std::size_t{0};
  }

  void close() override { pcm_.reset(); }
  void interrupt() noexcept override { poller_.interrupt(); }

 private:
  // Underrun: count it, prepare, and let the engine resync. Suspend: resume or prepare. HUYSYNC_RT
  bool recover(int err) noexcept {
    if (err == -EPIPE) {
      ++xruns_;
      written_ = 0;  // the device restarts its count after prepare
      return snd_pcm_prepare(pcm_.get()) == 0;
    }
    if (err == -ESTRPIPE) {
      if (snd_pcm_resume(pcm_.get()) == 0) return true;
      ++xruns_;
      written_ = 0;
      return snd_pcm_prepare(pcm_.get()) == 0;
    }
    return false;
  }

  device::DeviceInfo info_;
  std::string name_;
  std::string config_;
  util::Clock& clock_;
  PcmPtr pcm_;
  Poller poller_;
  device::StreamFormat format_{};
  std::vector<std::byte> conv_;
  std::vector<float> mono_;  // downmix scratch; empty for a stereo device
  std::int64_t written_ = 0;
  std::uint64_t xruns_ = 0;
};

class AlsaCapture final : public device::CaptureDevice {
 public:
  AlsaCapture(device::DeviceInfo info, std::string name, util::Clock& clock)
      : info_(std::move(info)), name_(std::move(name)), clock_(clock) {}
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }

  Result<device::StreamFormat> open(const device::StreamRequest& req) override {
    close();
    auto pcm = detail::open_pcm(name_, {}, SND_PCM_STREAM_CAPTURE);
    if (!pcm) return pcm.error();
    auto n = detail::negotiate(pcm->get(), req, false);
    if (!n) return n.error();
    if (auto s = poller_.attach(pcm->get()); !s) return s.error();
    format_ = n->format;
    conv_.resize(static_cast<std::size_t>(format_.buffer_size.count()) * format_.channels *
                 timeline::bytes_per_sample(format_.sample));
    if (int e = snd_pcm_start(pcm->get()); e < 0) return Error{map_error(e), "ALSA: cannot start capture"};
    timeline_.reset();
    pcm_ = std::move(pcm).value();
    return format_;
  }

  Result<device::CaptureChunk> read(std::span<float> out, Duration timeout) override {
    if (!pcm_) return Error{ErrorCode::kUnavailable};
    device::CaptureChunk c;
    const auto w = poller_.wait(pcm_.get(), timeout, POLLIN);
    if (w == device::WaitResult::kError) return Error{ErrorCode::kDisconnected};
    snd_pcm_status_t* st = nullptr;
    snd_pcm_status_alloca(&st);
    snd_pcm_status(pcm_.get(), st);
    snd_htimestamp_t ts{};
    snd_pcm_status_get_htstamp(st, &ts);
    const auto avail = static_cast<std::int64_t>(snd_pcm_status_get_avail(st));
    const std::size_t want =
        std::min(out.size() / format_.channels, static_cast<std::size_t>(std::max<std::int64_t>(avail, 0)));
    if (want == 0) return c;
    const snd_pcm_sframes_t r = snd_pcm_readi(pcm_.get(), conv_.data(), want);
    if (r < 0) {
      if (r == -EPIPE) snd_pcm_prepare(pcm_.get()), snd_pcm_start(pcm_.get());
      timeline_.reset();
      return c;  // the gap shows up as a jump in the next chunk's timestamp
    }
    c.frames = static_cast<std::size_t>(r);
    timeline::to_float(
        std::span<const std::byte>(conv_.data(),
                                   c.frames * format_.channels * timeline::bytes_per_sample(format_.sample)),
        format_.sample, out);
    const TimePoint now = (ts.tv_sec == 0 && ts.tv_nsec == 0) ? clock_.now() : from_htstamp(ts);
    // The oldest of the `avail` frames was captured avail/rate before the status timestamp.
    c.first_frame_time =
        timeline_.place(now - frames_to_duration(Frames{avail}, format_.rate), c.frames, format_.rate);
    return c;
  }

  void close() override { pcm_.reset(); }

 private:
  device::DeviceInfo info_;
  std::string name_;
  util::Clock& clock_;
  PcmPtr pcm_;
  Poller poller_;
  device::StreamFormat format_{};
  std::vector<std::byte> conv_;
  CaptureTimeline timeline_;
};

// Every PCM device of every card for one direction, as device ids and names.
std::vector<device::DeviceInfo> enumerate_pcms(snd_pcm_stream_t stream) {
  std::vector<device::DeviceInfo> out;
  int card = -1;
  while (snd_card_next(&card) == 0 && card >= 0) {
    snd_ctl_t* ctl = nullptr;
    const std::string hw = "hw:" + std::to_string(card);
    if (snd_ctl_open(&ctl, hw.c_str(), 0) < 0) continue;
    snd_ctl_card_info_t* ci = nullptr;
    snd_ctl_card_info_alloca(&ci);
    if (snd_ctl_card_info(ctl, ci) == 0) {
      const std::string card_id = snd_ctl_card_info_get_id(ci);
      const std::string card_name = snd_ctl_card_info_get_name(ci);
      const std::string driver = snd_ctl_card_info_get_driver(ci);
      int dev = -1;
      while (snd_ctl_pcm_next_device(ctl, &dev) == 0 && dev >= 0) {
        snd_pcm_info_t* pi = nullptr;
        snd_pcm_info_alloca(&pi);
        snd_pcm_info_set_device(pi, static_cast<unsigned>(dev));
        snd_pcm_info_set_subdevice(pi, 0);
        snd_pcm_info_set_stream(pi, stream);
        if (snd_ctl_pcm_info(ctl, pi) < 0) continue;
        device::DeviceInfo d;
        d.id = DeviceId{make_device_id(card_id, dev)};
        const std::string dev_name = snd_pcm_info_get_name(pi);
        d.name = card_name + ": " + dev_name;
        d.kind = classify(card_name, dev_name, driver);
        d.rates = {48000, 44100};
        out.push_back(std::move(d));
      }
    }
    snd_ctl_close(ctl);
  }
  return out;
}

class AlsaProvider final : public device::DeviceProvider {
 public:
  explicit AlsaProvider(util::Clock& clock) : clock_(clock) {}
  [[nodiscard]] std::string_view name() const noexcept override { return "alsa"; }

  std::vector<device::DeviceInfo> enumerate() override { return enumerate_pcms(SND_PCM_STREAM_PLAYBACK); }

  device::Subscription on_change(device::DeviceCallback) override { return device::Subscription{}; }

  std::unique_ptr<device::OutputDevice> create(const DeviceId& id) override {
    const auto pcm = pcm_name_from_id(id.str());
    if (!pcm) return nullptr;
    for (auto& d : enumerate()) {
      if (d.id == id) return make_output(std::move(d), *pcm, clock_);
    }
    return nullptr;
  }

 private:
  util::Clock& clock_;
};

}  // namespace

std::optional<std::string> first_capture_pcm() {
  for (const auto& d : enumerate_pcms(SND_PCM_STREAM_CAPTURE)) {
    if (auto name = pcm_name_from_id(d.id.str())) return name;
  }
  return std::nullopt;
}

std::unique_ptr<device::OutputDevice> make_output(device::DeviceInfo info, std::string pcm_name,
                                                  util::Clock& clock, std::string config) {
  return std::make_unique<AlsaOutput>(std::move(info), std::move(pcm_name), clock, std::move(config));
}

std::unique_ptr<device::CaptureDevice> make_capture(device::DeviceInfo info, std::string pcm_name,
                                                    util::Clock& clock) {
  return std::make_unique<AlsaCapture>(std::move(info), std::move(pcm_name), clock);
}

std::unique_ptr<device::DeviceProvider> make_provider(util::Clock& clock) {
  return std::make_unique<AlsaProvider>(clock);
}

}  // namespace huysync::backends::alsa
