// UNVERIFIED against a live PipeWire daemon (see the header).
#include "pipewire_backend.hpp"

#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

#include <pipewire/pipewire.h>
#include <poll.h>
#include <spa/param/audio/format-utils.h>
#include <spa/utils/dict.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include "pipewire_logic.hpp"
#include "posix/unique_fd.hpp"

namespace huysync::backends::pipewire {

// --- lock-free stereo float ring between our thread and PipeWire's process callback -----------------
class FloatRing {
 public:
  explicit FloatRing(std::size_t frames) : cap_(std::bit_ceil(frames)), data_(cap_ * 2) {}
  std::size_t write(std::span<const float> in) noexcept {  // producer
    const std::size_t h = head_.load(std::memory_order_relaxed);
    const std::size_t free = cap_ - (h - tail_.load(std::memory_order_acquire));
    const std::size_t n = std::min(free, in.size() / 2);
    for (std::size_t i = 0; i < n; ++i) {
      data_[((h + i) & (cap_ - 1)) * 2] = in[2 * i];
      data_[((h + i) & (cap_ - 1)) * 2 + 1] = in[2 * i + 1];
    }
    head_.store(h + n, std::memory_order_release);
    return n;
  }
  std::size_t read(float* out, std::size_t frames) noexcept {  // consumer
    const std::size_t t = tail_.load(std::memory_order_relaxed);
    const std::size_t n = std::min(frames, head_.load(std::memory_order_acquire) - t);
    for (std::size_t i = 0; i < n; ++i) {
      out[2 * i] = data_[((t + i) & (cap_ - 1)) * 2];
      out[2 * i + 1] = data_[((t + i) & (cap_ - 1)) * 2 + 1];
    }
    tail_.store(t + n, std::memory_order_release);
    return n;
  }
  [[nodiscard]] std::size_t fill() const noexcept {
    return head_.load(std::memory_order_acquire) - tail_.load(std::memory_order_acquire);
  }

 private:
  std::size_t cap_;
  std::vector<float> data_;
  std::atomic<std::size_t> head_{0};
  std::atomic<std::size_t> tail_{0};
};

// --- the shared session -------------------------------------------------------------------------------
class Session {
 public:
  explicit Session(util::Clock& clock) : clock_(clock) {}
  ~Session() {
    if (loop_) pw_thread_loop_stop(loop_);
    if (registry_) pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry_));
    if (core_) pw_core_disconnect(core_);
    if (context_) pw_context_destroy(context_);
    if (loop_) pw_thread_loop_destroy(loop_);
    pw_deinit();
  }
  Session(const Session&) = delete;
  Session& operator=(const Session&) = delete;

  Status start() {
    pw_init(nullptr, nullptr);
    loop_ = pw_thread_loop_new("huysync-pw", nullptr);
    if (!loop_) return Error{ErrorCode::kUnavailable, "PipeWire: cannot create loop"};
    context_ = pw_context_new(pw_thread_loop_get_loop(loop_), nullptr, 0);
    if (!context_) return Error{ErrorCode::kUnavailable, "PipeWire: cannot create context"};
    if (pw_thread_loop_start(loop_) < 0) return Error{ErrorCode::kUnavailable, "PipeWire: cannot start loop"};
    const Lock lock(*this);
    core_ = pw_context_connect(context_, nullptr, 0);
    if (!core_) return Error{ErrorCode::kUnavailable, "PipeWire is not running"};
    core_events_.version = PW_VERSION_CORE_EVENTS;
    core_events_.done = &Session::on_done;
    pw_core_add_listener(core_, &core_listener_, &core_events_, this);
    registry_ = pw_core_get_registry(core_, PW_VERSION_REGISTRY, 0);
    reg_events_.version = PW_VERSION_REGISTRY_EVENTS;
    reg_events_.global = &Session::on_global;
    reg_events_.global_remove = &Session::on_global_remove;
    pw_registry_add_listener(registry_, &reg_listener_, &reg_events_, this);
    roundtrip_locked();
    return ok_status();
  }

  struct Lock {
    explicit Lock(Session& s) : s_(s) { pw_thread_loop_lock(s_.loop_); }
    ~Lock() { pw_thread_loop_unlock(s_.loop_); }
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;
    Session& s_;
  };

  void roundtrip_locked() {
    done_ = false;
    pending_ = pw_core_sync(core_, PW_ID_CORE, 0);
    while (!done_) pw_thread_loop_wait(loop_);
  }

  std::vector<device::DeviceInfo> sinks() {
    const std::lock_guard lock(nodes_mutex_);
    std::vector<device::DeviceInfo> out;
    for (const auto& [id, props] : nodes_) {
      if (auto d = node_to_device(props)) out.push_back(std::move(*d));
    }
    return out;
  }

  int subscribe(device::DeviceCallback cb) {
    const std::lock_guard lock(nodes_mutex_);
    callbacks_[next_cb_] = std::move(cb);
    return next_cb_++;
  }
  void unsubscribe(int key) {
    const std::lock_guard lock(nodes_mutex_);
    callbacks_.erase(key);
  }

  pw_thread_loop* loop() { return loop_; }
  pw_core* core() { return core_; }
  util::Clock& clock() { return clock_; }

 private:
  static void on_done(void* data, uint32_t id, int seq) {
    auto* s = static_cast<Session*>(data);
    if (id == PW_ID_CORE && seq == s->pending_) {
      s->done_ = true;
      pw_thread_loop_signal(s->loop_, false);
    }
  }
  static void on_global(void* data, uint32_t id, uint32_t, const char* type, uint32_t,
                        const spa_dict* props) {
    if (props == nullptr || std::strcmp(type, PW_TYPE_INTERFACE_Node) != 0) return;
    auto* s = static_cast<Session*>(data);
    Props p;
    const spa_dict_item* item = nullptr;
    spa_dict_for_each(item, props) p.emplace(item->key, item->value != nullptr ? item->value : "");
    const auto dev = node_to_device(p);
    std::vector<device::DeviceCallback> cbs;
    {
      const std::lock_guard lock(s->nodes_mutex_);
      s->nodes_[id] = std::move(p);
      for (const auto& [k, cb] : s->callbacks_) cbs.push_back(cb);
    }
    if (dev) {
      for (auto& cb : cbs) cb(device::DeviceChange::kAdded, *dev);
    }
  }
  static void on_global_remove(void* data, uint32_t id) {
    auto* s = static_cast<Session*>(data);
    std::optional<device::DeviceInfo> dev;
    std::vector<device::DeviceCallback> cbs;
    {
      const std::lock_guard lock(s->nodes_mutex_);
      const auto it = s->nodes_.find(id);
      if (it == s->nodes_.end()) return;
      dev = node_to_device(it->second);
      s->nodes_.erase(it);
      for (const auto& [k, cb] : s->callbacks_) cbs.push_back(cb);
    }
    if (dev) {
      for (auto& cb : cbs) cb(device::DeviceChange::kRemoved, *dev);
    }
  }

  util::Clock& clock_;
  pw_thread_loop* loop_ = nullptr;
  pw_context* context_ = nullptr;
  pw_core* core_ = nullptr;
  pw_registry* registry_ = nullptr;
  spa_hook core_listener_{};
  spa_hook reg_listener_{};
  pw_core_events core_events_{};
  pw_registry_events reg_events_{};
  int pending_ = 0;
  bool done_ = false;
  std::mutex nodes_mutex_;
  std::map<uint32_t, Props> nodes_;
  std::map<int, device::DeviceCallback> callbacks_;
  int next_cb_ = 0;
};

namespace {

const spa_pod* audio_format(spa_pod_builder* b, std::uint32_t rate, std::uint32_t channels) {
  spa_audio_info_raw info{};
  info.format = SPA_AUDIO_FORMAT_F32;
  info.rate = rate;
  info.channels = channels;
  info.position[0] = channels == 1 ? SPA_AUDIO_CHANNEL_MONO : SPA_AUDIO_CHANNEL_FL;
  info.position[1] = SPA_AUDIO_CHANNEL_FR;
  return spa_format_audio_raw_build(b, SPA_PARAM_EnumFormat, &info);
}

void signal_fd(int fd) noexcept {
  const std::uint64_t one = 1;
  [[maybe_unused]] const auto n = ::write(fd, &one, sizeof(one));
}

// Waits for `fd` (or `wake`) up to `timeout`. HUYSYNC_RT
device::WaitResult wait_fd(int fd, int wake, Duration timeout) noexcept {
  pollfd fds[2] = {{fd, POLLIN, 0}, {wake, POLLIN, 0}};
  const auto ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count());
  const int r = ::poll(fds, 2, ms);
  std::uint64_t v = 0;
  if ((fds[1].revents & POLLIN) != 0) {
    [[maybe_unused]] const auto n = ::read(wake, &v, sizeof(v));
    return device::WaitResult::kInterrupted;
  }
  if ((fds[0].revents & POLLIN) != 0) [[maybe_unused]]
    const auto n = ::read(fd, &v, sizeof(v));
  return r > 0 ? device::WaitResult::kReady : device::WaitResult::kTimeout;
}

class PipeWireOutput final : public device::OutputDevice {
 public:
  PipeWireOutput(std::shared_ptr<Session> s, device::DeviceInfo info, std::string node)
      : session_(std::move(s)),
        info_(std::move(info)),
        node_(std::move(node)),
        ready_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)),
        wake_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {}
  ~PipeWireOutput() override { close(); }

  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }

  Result<device::StreamFormat> open(const device::StreamRequest& req) override {
    close();
    rate_ = info_.rates.empty() ? kInternalRate.hz() : info_.rates.front();
    const auto period = static_cast<std::uint32_t>(to_seconds(req.period) * rate_);
    target_ = static_cast<std::int64_t>(to_seconds(req.buffer_target) * rate_);
    ring_ = std::make_unique<FloatRing>(static_cast<std::size_t>(4 * target_ + 4 * period));
    events_.version = PW_VERSION_STREAM_EVENTS;
    events_.process = &PipeWireOutput::on_process;
    const std::string latency = std::to_string(period) + "/" + std::to_string(rate_);
    const Session::Lock lock(*session_);
    pw_properties* props =
        pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE,
                          "Music", PW_KEY_TARGET_OBJECT, node_.c_str(), PW_KEY_NODE_DONT_RECONNECT, "true",
                          PW_KEY_NODE_LATENCY, latency.c_str(), PW_KEY_NODE_NAME, "huysync-output", nullptr);
    stream_ = pw_stream_new(session_->core(), "HuygenSync output", props);
    if (!stream_) return Error{ErrorCode::kUnavailable, "PipeWire: cannot create stream"};
    pw_stream_add_listener(stream_, &listener_, &events_, this);
    std::uint8_t buf[1024];
    spa_pod_builder b{};
    spa_pod_builder_init(&b, buf, sizeof(buf));
    const spa_pod* params[1] = {audio_format(&b, rate_, 2)};
    const auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS |
                                                    PW_STREAM_FLAG_RT_PROCESS);
    if (pw_stream_connect(stream_, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params, 1) < 0) {
      return Error{ErrorCode::kUnavailable, "PipeWire: cannot connect to " + node_};
    }
    written_ = 0;
    device::StreamFormat f;
    f.rate = SampleRate{rate_};
    f.channels = 2;
    f.sample = timeline::SampleFormat::kF32;
    f.buffer_size = Frames{4 * target_ + 4 * period};
    f.period_size = Frames{period};
    return f;
  }

  // Ready only when the fillable queue (our ring and the stream's queue, not the graph's delay) is below
  // the target: the same measure the engine uses to decide how much to write. HUYSYNC_RT
  device::WaitResult wait_writable(Duration timeout) override {
    if (!stream_ || failed_.load(std::memory_order_acquire)) return device::WaitResult::kError;
    const StreamTime st = stream_time();
    const std::int64_t fillable =
        queued_frames(st, static_cast<std::int64_t>(ring_->fill()), rate_, 8) - graph_frames(st, rate_);
    if (fillable < target_) return device::WaitResult::kReady;
    return wait_fd(ready_.get(), wake_.get(), timeout);
  }

  device::TimingSnapshot timing() override {
    device::TimingSnapshot t;
    if (!stream_) return t;
    const StreamTime st = stream_time();
    t.valid = true;
    t.frames_written = written_;
    const std::int64_t queued = queued_frames(st, static_cast<std::int64_t>(ring_->fill()), rate_, 8);
    const std::int64_t fillable = queued - graph_frames(st, rate_);
    // Before our audio has crossed the graph, the graph's delay is longer than what we wrote; never report
    // more queued than written, and keep the fillable part exact so the engine does not overfill.
    t.frames_queued = std::min(queued, written_);
    t.frames_fixed = t.frames_queued - std::min(fillable, t.frames_queued);
    t.timestamp = st.now_ns != 0 ? TimePoint{Duration{st.now_ns}} : session_->clock().now();
    t.xruns = xruns_.load(std::memory_order_relaxed);
    return t;
  }

  Result<std::size_t> write(std::span<const float> frames) override {
    if (!stream_ || failed_.load(std::memory_order_acquire)) return Error{ErrorCode::kDisconnected};
    const std::size_t n = ring_->write(frames);
    written_ += static_cast<std::int64_t>(n);
    started_.store(true, std::memory_order_release);
    return n;
  }

  void close() override {
    if (!stream_) return;
    const Session::Lock lock(*session_);
    pw_stream_destroy(stream_);
    stream_ = nullptr;
  }
  void interrupt() noexcept override { signal_fd(wake_.get()); }

 private:
  // pw_stream_get_time_n is safe to call from any thread, including real-time ones. HUYSYNC_RT
  StreamTime stream_time() const noexcept {
    pw_time pt{};
    pw_stream_get_time_n(stream_, &pt, sizeof(pt));
    return StreamTime{pt.now, pt.delay, pt.queued, pt.rate.denom};
  }

  // PipeWire's real-time process callback: drain the ring into the next buffer. HUYSYNC_RT
  static void on_process(void* data) {
    auto* self = static_cast<PipeWireOutput*>(data);
    pw_buffer* b = pw_stream_dequeue_buffer(self->stream_);
    if (b == nullptr) return;
    spa_data& d = b->buffer->datas[0];
    auto* dst = static_cast<float*>(d.data);
    if (dst != nullptr) {
      std::uint32_t frames = d.maxsize / 8;
      if (b->requested != 0)
        frames = std::min<std::uint32_t>(frames, static_cast<std::uint32_t>(b->requested));
      const std::size_t got = self->ring_->read(dst, frames);
      if (got < frames) {
        std::memset(dst + 2 * got, 0, (frames - got) * 8);
        if (self->started_.load(std::memory_order_acquire))
          self->xruns_.fetch_add(1, std::memory_order_relaxed);
      }
      d.chunk->offset = 0;
      d.chunk->stride = 8;
      d.chunk->size = frames * 8;
    }
    pw_stream_queue_buffer(self->stream_, b);
    signal_fd(self->ready_.get());
  }

  std::shared_ptr<Session> session_;
  device::DeviceInfo info_;
  std::string node_;
  pw_stream* stream_ = nullptr;
  spa_hook listener_{};
  pw_stream_events events_{};
  std::unique_ptr<FloatRing> ring_;
  posix::UniqueFd ready_;
  posix::UniqueFd wake_;
  std::uint32_t rate_ = 48000;
  std::int64_t target_ = 0;
  std::int64_t written_ = 0;
  std::atomic<std::uint64_t> xruns_{0};
  std::atomic<bool> started_{false};
  std::atomic<bool> failed_{false};
};

class PipeWireProvider final : public device::DeviceProvider {
 public:
  explicit PipeWireProvider(std::shared_ptr<Session> s) : session_(std::move(s)) {}
  [[nodiscard]] std::string_view name() const noexcept override { return "pipewire"; }
  std::vector<device::DeviceInfo> enumerate() override { return session_->sinks(); }
  device::Subscription on_change(device::DeviceCallback cb) override {
    const int key = session_->subscribe(std::move(cb));
    return device::Subscription([s = session_, key] { s->unsubscribe(key); });
  }
  std::unique_ptr<device::OutputDevice> create(const DeviceId& id) override {
    const auto node = node_name_from_id(id.str());
    if (!node) return nullptr;
    for (auto& d : session_->sinks()) {
      if (d.id == id) return std::make_unique<PipeWireOutput>(session_, std::move(d), *node);
    }
    return nullptr;
  }

 private:
  std::shared_ptr<Session> session_;
};

// Captures the monitor of the "HuygenSync" virtual sink, which this object creates and owns.
class LoopbackCapture final : public device::CaptureDevice {
 public:
  explicit LoopbackCapture(std::shared_ptr<Session> s)
      : session_(std::move(s)),
        ready_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)),
        wake_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {
    info_.id = DeviceId{std::string("pw:") + kVirtualSinkName};
    info_.name = kVirtualSinkDescription;
    info_.kind = device::DeviceKind::kVirtual;
  }
  ~LoopbackCapture() override { close(); }
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }

  Result<device::StreamFormat> open(const device::StreamRequest&) override {
    close();
    ring_ = std::make_unique<FloatRing>(48000);
    const Session::Lock lock(*session_);
    pw_properties* sink =
        pw_properties_new("factory.name", "support.null-audio-sink", PW_KEY_NODE_NAME, kVirtualSinkName,
                          PW_KEY_NODE_DESCRIPTION, kVirtualSinkDescription, PW_KEY_MEDIA_CLASS, "Audio/Sink",
                          "audio.position", "FL,FR", "object.linger", "false", nullptr);
    sink_ = static_cast<pw_proxy*>(pw_core_create_object(session_->core(), "adapter", PW_TYPE_INTERFACE_Node,
                                                         PW_VERSION_NODE, &sink->dict, 0));
    pw_properties_free(sink);
    if (!sink_) return Error{ErrorCode::kUnavailable, "PipeWire: cannot create the HuygenSync sink"};
    events_.version = PW_VERSION_STREAM_EVENTS;
    events_.process = &LoopbackCapture::on_process;
    pw_properties* props = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_TARGET_OBJECT, kVirtualSinkName,
        PW_KEY_STREAM_CAPTURE_SINK, "true", PW_KEY_NODE_NAME, "huysync-loopback", nullptr);
    stream_ = pw_stream_new(session_->core(), "HuygenSync loopback", props);
    if (!stream_) return Error{ErrorCode::kUnavailable, "PipeWire: cannot create the capture stream"};
    pw_stream_add_listener(stream_, &listener_, &events_, this);
    std::uint8_t buf[1024];
    spa_pod_builder b{};
    spa_pod_builder_init(&b, buf, sizeof(buf));
    const spa_pod* params[1] = {audio_format(&b, 48000, 2)};
    const auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS |
                                                    PW_STREAM_FLAG_RT_PROCESS);
    if (pw_stream_connect(stream_, PW_DIRECTION_INPUT, PW_ID_ANY, flags, params, 1) < 0) {
      return Error{ErrorCode::kUnavailable, "PipeWire: cannot capture the HuygenSync sink"};
    }
    device::StreamFormat f;
    f.rate = kInternalRate;
    f.channels = 2;
    f.sample = timeline::SampleFormat::kF32;
    f.buffer_size = Frames{48000};
    f.period_size = Frames{480};
    return f;
  }

  Result<device::CaptureChunk> read(std::span<float> out, Duration timeout) override {
    device::CaptureChunk c;
    if (!stream_) return Error{ErrorCode::kUnavailable};
    if (ring_->fill() == 0) (void)wait_fd(ready_.get(), wake_.get(), timeout);
    const std::size_t backlog = ring_->fill();
    c.frames = ring_->read(out.data(), out.size() / 2);
    c.first_frame_time = session_->clock().now() -
                         frames_to_duration(Frames{static_cast<std::int64_t>(backlog)}, kInternalRate);
    return c;
  }

  void close() override {
    if (!stream_ && !sink_) return;
    const Session::Lock lock(*session_);
    if (stream_) pw_stream_destroy(stream_);
    if (sink_) pw_proxy_destroy(sink_);
    stream_ = nullptr;
    sink_ = nullptr;
  }

 private:
  static void on_process(void* data) {  // HUYSYNC_RT
    auto* self = static_cast<LoopbackCapture*>(data);
    pw_buffer* b = pw_stream_dequeue_buffer(self->stream_);
    if (b == nullptr) return;
    const spa_data& d = b->buffer->datas[0];
    if (d.data != nullptr && d.chunk != nullptr) {
      const auto* src = static_cast<const float*>(d.data) + d.chunk->offset / 4;
      self->ring_->write(std::span<const float>(src, d.chunk->size / 4));
    }
    pw_stream_queue_buffer(self->stream_, b);
    signal_fd(self->ready_.get());
  }

  std::shared_ptr<Session> session_;
  device::DeviceInfo info_;
  pw_proxy* sink_ = nullptr;
  pw_stream* stream_ = nullptr;
  spa_hook listener_{};
  pw_stream_events events_{};
  std::unique_ptr<FloatRing> ring_;
  posix::UniqueFd ready_;
  posix::UniqueFd wake_;
};

class PipeWireLoopback final : public source::LoopbackProvider {
 public:
  explicit PipeWireLoopback(std::shared_ptr<Session> s) : session_(std::move(s)) {}
  Result<std::unique_ptr<device::CaptureDevice>> open_loopback() override {
    return std::unique_ptr<device::CaptureDevice>(std::make_unique<LoopbackCapture>(session_));
  }

 private:
  std::shared_ptr<Session> session_;
};

}  // namespace

Result<std::shared_ptr<Session>> connect(util::Clock& clock) {
  auto s = std::make_shared<Session>(clock);
  if (auto st = s->start(); !st) return st.error();
  return s;
}

std::unique_ptr<device::DeviceProvider> make_provider(std::shared_ptr<Session> session) {
  return std::make_unique<PipeWireProvider>(std::move(session));
}

std::unique_ptr<source::LoopbackProvider> make_loopback(std::shared_ptr<Session> session) {
  return std::make_unique<PipeWireLoopback>(std::move(session));
}

}  // namespace huysync::backends::pipewire
