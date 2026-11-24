#include "alsa_output.hpp"

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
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
    c.measured_time = now - frames_to_duration(Frames{avail}, format_.rate);
    c.first_frame_time = timeline_.place(c.measured_time, c.frames, format_.rate);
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

// A card's "Headphone Jack" control: whether something is plugged in, or nothing when it has none.
std::optional<bool> headphone_plugged(snd_ctl_t* ctl) {
  snd_ctl_elem_id_t* id = nullptr;
  snd_ctl_elem_id_alloca(&id);
  snd_ctl_elem_id_set_interface(id, SND_CTL_ELEM_IFACE_CARD);
  snd_ctl_elem_id_set_name(id, "Headphone Jack");
  snd_ctl_elem_value_t* v = nullptr;
  snd_ctl_elem_value_alloca(&v);
  snd_ctl_elem_value_set_id(v, id);
  if (snd_ctl_elem_read(ctl, v) < 0) return std::nullopt;
  return snd_ctl_elem_value_get_boolean(v, 0) != 0;
}

// Every PCM device of every card for one direction, as device ids and names. A headphone jack that has a
// PCM of its own is listed for playback only while something is plugged into it.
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
      std::vector<std::pair<int, std::string>> pcms;
      int dev = -1;
      while (snd_ctl_pcm_next_device(ctl, &dev) == 0 && dev >= 0) {
        snd_pcm_info_t* pi = nullptr;
        snd_pcm_info_alloca(&pi);
        snd_pcm_info_set_device(pi, static_cast<unsigned>(dev));
        snd_pcm_info_set_subdevice(pi, 0);
        snd_pcm_info_set_stream(pi, stream);
        if (snd_ctl_pcm_info(ctl, pi) < 0) continue;
        pcms.emplace_back(dev, snd_pcm_info_get_name(pi));
      }
      const bool has_alt =
          std::any_of(pcms.begin(), pcms.end(), [](const auto& p) { return is_alt_analog(p.second); });
      const bool unplugged = has_alt && stream == SND_PCM_STREAM_PLAYBACK &&
                             headphone_plugged(ctl) == std::optional<bool>(false);
      for (const auto& [d, dev_name] : pcms) {
        if (unplugged && is_alt_analog(dev_name)) continue;
        device::DeviceInfo info;
        info.id = DeviceId{make_device_id(card_id, d)};
        info.name = output_name(card_name, dev_name, has_alt);
        info.kind = classify(card_name, dev_name, driver);
        info.rates = {48000, 44100};
        out.push_back(std::move(info));
      }
    }
    snd_ctl_close(ctl);
  }
  return out;
}

// Wired outputs. Cards come and go rarely; what changes is a headphone jack that has a PCM of its own: the
// provider watches every card's control events and says when such headphones are plugged in or out.
// The watch runs on its own thread (not real-time) from the first on_change() until destruction.
class AlsaProvider final : public device::DeviceProvider {
 public:
  explicit AlsaProvider(util::Clock& clock)
      : clock_(clock), wake_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}
  ~AlsaProvider() override {
    if (watcher_.joinable()) {
      watcher_.request_stop();
      const std::uint64_t one = 1;
      [[maybe_unused]] const auto n = ::write(wake_.get(), &one, sizeof(one));
      watcher_.join();
    }
  }
  AlsaProvider(const AlsaProvider&) = delete;
  AlsaProvider& operator=(const AlsaProvider&) = delete;

  [[nodiscard]] std::string_view name() const noexcept override { return "alsa"; }

  std::vector<device::DeviceInfo> enumerate() override { return enumerate_pcms(SND_PCM_STREAM_PLAYBACK); }

  device::Subscription on_change(device::DeviceCallback cb) override {
    const std::lock_guard lock(mutex_);
    const int key = next_key_++;
    callbacks_[key] = std::move(cb);
    if (!watcher_.joinable()) watcher_ = std::jthread([this](const std::stop_token& st) { watch(st); });
    return device::Subscription([this, key] {
      const std::lock_guard l(mutex_);
      callbacks_.erase(key);
    });
  }

  std::unique_ptr<device::OutputDevice> create(const DeviceId& id) override {
    const auto pcm = pcm_name_from_id(id.str());
    if (!pcm) return nullptr;
    for (auto& d : enumerate()) {
      if (d.id == id) return make_output(std::move(d), *pcm, clock_);
    }
    return nullptr;
  }

 private:
  using Ctl = std::unique_ptr<snd_ctl_t, int (*)(snd_ctl_t*)>;

  // Every card's control device, told to report element changes. Read again when a card comes or goes.
  static std::vector<Ctl> open_controls() {
    std::vector<Ctl> ctls;
    int card = -1;
    while (snd_card_next(&card) == 0 && card >= 0) {
      snd_ctl_t* raw = nullptr;
      const std::string hw = "hw:" + std::to_string(card);
      if (snd_ctl_open(&raw, hw.c_str(), SND_CTL_NONBLOCK) < 0) continue;
      Ctl ctl(raw, &snd_ctl_close);
      if (snd_ctl_subscribe_events(ctl.get(), 1) < 0) continue;
      ctls.push_back(std::move(ctl));
    }
    return ctls;
  }

  static std::map<std::string, device::DeviceInfo> jack_outputs() {
    std::map<std::string, device::DeviceInfo> out;
    for (auto& d : enumerate_pcms(SND_PCM_STREAM_PLAYBACK)) {
      if (d.kind == device::DeviceKind::kJack) out.emplace(d.id.str(), std::move(d));
    }
    return out;
  }

  void tell(device::DeviceChange change, const device::DeviceInfo& info) {
    std::vector<device::DeviceCallback> cbs;
    {
      const std::lock_guard lock(mutex_);
      for (const auto& [k, cb] : callbacks_) cbs.push_back(cb);
    }
    for (const auto& cb : cbs) cb(change, info);
  }

  void watch(const std::stop_token& st) {
    constexpr int kRescanMs = 5000;  // a card plugged in (USB) shows up within this
    auto known = jack_outputs();
    auto ctls = open_controls();
    while (!st.stop_requested()) {
      std::vector<pollfd> fds;
      for (const auto& c : ctls) {
        const int n = snd_ctl_poll_descriptors_count(c.get());
        if (n <= 0) continue;
        const auto at = fds.size();
        fds.resize(at + static_cast<std::size_t>(n));
        snd_ctl_poll_descriptors(c.get(), fds.data() + at, static_cast<unsigned>(n));
      }
      fds.push_back(pollfd{wake_.get(), POLLIN, 0});
      const int r = ::poll(fds.data(), fds.size(), kRescanMs);
      if (st.stop_requested()) break;
      if (r > 0) {
        snd_ctl_event_t* ev = nullptr;
        snd_ctl_event_alloca(&ev);
        for (const auto& c : ctls) {
          while (snd_ctl_read(c.get(), ev) > 0) {
          }
        }
      } else {
        ctls = open_controls();
      }
      auto now = jack_outputs();
      for (const auto& [id, info] : now) {
        if (!known.contains(id)) tell(device::DeviceChange::kAdded, info);
      }
      for (const auto& [id, info] : known) {
        if (!now.contains(id)) tell(device::DeviceChange::kRemoved, info);
      }
      known = std::move(now);
    }
  }

  util::Clock& clock_;
  posix::UniqueFd wake_;
  std::mutex mutex_;
  std::map<int, device::DeviceCallback> callbacks_;
  int next_key_ = 0;
  std::jthread watcher_;  // last: joined before the members it uses go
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
