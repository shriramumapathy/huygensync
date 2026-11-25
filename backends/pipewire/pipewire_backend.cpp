// UNVERIFIED against a live PipeWire daemon (see the header).
#include "pipewire_backend.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

#include <pipewire/pipewire.h>
#include <poll.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/latency-utils.h>
#include <spa/param/props.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#include <spa/utils/dict.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include "posix/unique_fd.hpp"

namespace huysync::backends::pipewire {

namespace {
constexpr const char* kVirtualSinkName = "huysync_sink";
// Above the desktop's own sinks, so the desktop plays into this one while it exists (WirePlumber picks
// the default sink by priority.session; a card's sinks sit at about 1000).
constexpr const char* kVirtualSinkPriority = "2000";
}  // namespace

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
  util::Clock& clock_;
  pw_thread_loop* loop_ = nullptr;
  pw_context* context_ = nullptr;
  pw_core* core_ = nullptr;
  spa_hook core_listener_{};
  pw_core_events core_events_{};
  int pending_ = 0;
  bool done_ = false;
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

// Captures the monitor of the "HuygenSync" virtual sink, which this object creates and owns.
// The lip-sync figure and the sink it belongs on, shared by the provider (which is told the figure) and
// the capture that owns the "HuygenSync" sink while it is open. Always taken after the PipeWire lock.
struct SinkLatency {
  std::mutex mutex;
  pw_proxy* sink = nullptr;  // the node of the open sink, or none
  std::optional<std::int64_t> ns;

  // With the PipeWire lock held: the sink tells PipeWire how late what is played into it is heard, and
  // PipeWire passes that on to the players (lip-sync). UNVERIFIED: whether it reaches them.
  void apply_locked() {
    if (!sink || !ns) return;
    std::uint8_t buf[256];
    spa_pod_builder b{};
    spa_pod_builder_init(&b, buf, sizeof(buf));
    spa_process_latency_info info{};
    info.ns = *ns;
    const spa_pod* param = spa_process_latency_build(&b, SPA_PARAM_ProcessLatency, &info);
    pw_node_set_param(reinterpret_cast<pw_node*>(sink), SPA_PARAM_ProcessLatency, 0, param);
  }
};

// The desktop's volume for the "HuygenSync" sink (source::DesktopVolume), shared like SinkLatency: the
// provider is told what the group has and who wants to hear of changes; the open sink reports them.
// Always taken after the PipeWire lock.
struct SinkVolume {
  std::mutex mutex;
  std::function<void(double)> callback;
  source::VolumeEcho echo;
  double wanted = 1.0;
  pw_node* node = nullptr;  // the open sink, or none

  // With both locks held: the sink shows `wanted`, unmuted.
  void apply_locked() {
    if (!node) return;
    std::uint8_t buf[256];
    spa_pod_builder b{};
    spa_pod_builder_init(&b, buf, sizeof(buf));
    float v[2] = {static_cast<float>(wanted), static_cast<float>(wanted)};
    spa_pod_frame f{};
    spa_pod_builder_push_object(&b, &f, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props);
    spa_pod_builder_prop(&b, SPA_PROP_channelVolumes, 0);
    spa_pod_builder_array(&b, sizeof(float), SPA_TYPE_Float, 2, v);
    spa_pod_builder_prop(&b, SPA_PROP_mute, 0);
    spa_pod_builder_bool(&b, false);
    const auto* param = static_cast<const spa_pod*>(spa_pod_builder_pop(&b, &f));
    pw_node_set_param(node, SPA_PARAM_Props, 0, param);
  }
};

// The level a Props object gives: the loudest channel, or 0 when muted. Nothing if it has no volumes.
std::optional<double> volume_of(const spa_pod* param) {
  if (param == nullptr || !spa_pod_is_object_type(param, SPA_TYPE_OBJECT_Props)) return std::nullopt;
  const auto* obj = reinterpret_cast<const spa_pod_object*>(param);
  std::optional<double> level;
  bool muted = false;
  for (const spa_pod_prop* p = spa_pod_prop_first(&obj->body);
       spa_pod_prop_is_inside(&obj->body, obj->pod.size, p); p = spa_pod_prop_next(p)) {
    if (p->key == SPA_PROP_channelVolumes) {
      float v[SPA_AUDIO_MAX_CHANNELS];
      const std::uint32_t n = spa_pod_copy_array(&p->value, SPA_TYPE_Float, v, SPA_AUDIO_MAX_CHANNELS);
      if (n > 0) level = *std::max_element(v, v + n);
    } else if (p->key == SPA_PROP_mute) {
      bool m = false;
      if (spa_pod_get_bool(&p->value, &m) >= 0) muted = m;
    }
  }
  if (!level) return std::nullopt;
  return muted ? 0.0 : *level;
}

class LoopbackCapture final : public device::CaptureDevice {
 public:
  LoopbackCapture(std::shared_ptr<Session> s, std::shared_ptr<SinkLatency> latency,
                  std::shared_ptr<SinkVolume> volume, std::string label)
      : label_(label.empty() ? std::string("HuygenSync") : std::move(label)),
        session_(std::move(s)),
        latency_(std::move(latency)),
        volume_(std::move(volume)),
        ready_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)),
        wake_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {
    info_.id = DeviceId{std::string("pw:") + kVirtualSinkName};
    info_.name = label_;
    info_.kind = device::DeviceKind::kVirtual;
  }
  ~LoopbackCapture() override { close(); }
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }

  Result<device::StreamFormat> open(const device::StreamRequest&) override {
    close();
    ring_ = std::make_unique<FloatRing>(48000);
    const Session::Lock lock(*session_);
    pw_properties* sink = pw_properties_new(
        "factory.name", "support.null-audio-sink", PW_KEY_NODE_NAME, kVirtualSinkName,
        PW_KEY_NODE_DESCRIPTION, label_.c_str(), PW_KEY_MEDIA_CLASS, "Audio/Sink", PW_KEY_PRIORITY_SESSION,
        kVirtualSinkPriority, "audio.position", "FL,FR", "object.linger", "false", nullptr);
    sink_ = static_cast<pw_proxy*>(pw_core_create_object(session_->core(), "adapter", PW_TYPE_INTERFACE_Node,
                                                         PW_VERSION_NODE, &sink->dict, 0));
    pw_properties_free(sink);
    if (!sink_) return Error{ErrorCode::kUnavailable, "PipeWire: cannot create the HuygenSync sink"};
    {
      const std::lock_guard l(latency_->mutex);
      latency_->sink = sink_;
      latency_->apply_locked();  // the figure the daemon already has
    }
    // The desktop's volume keys set this sink's volume: they are followed, and it shows the group's.
    node_events_.version = PW_VERSION_NODE_EVENTS;
    node_events_.param = &LoopbackCapture::on_param;
    auto* node = reinterpret_cast<pw_node*>(sink_);
    pw_node_add_listener(node, &node_listener_, &node_events_, volume_.get());
    std::uint32_t watched[] = {SPA_PARAM_Props};
    pw_node_subscribe_params(node, watched, 1);
    {
      const std::lock_guard l(volume_->mutex);
      volume_->node = node;
      volume_->echo.new_sink(volume_->wanted);
      volume_->apply_locked();
    }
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
    c.measured_time = c.first_frame_time;
    return c;
  }

  void close() override {
    if (!stream_ && !sink_) return;
    const Session::Lock lock(*session_);
    {
      const std::lock_guard l(latency_->mutex);
      if (latency_->sink == sink_) latency_->sink = nullptr;
    }
    if (sink_) {
      const std::lock_guard l(volume_->mutex);
      if (volume_->node == reinterpret_cast<pw_node*>(sink_)) volume_->node = nullptr;
      spa_hook_remove(&node_listener_);
    }
    if (stream_) pw_stream_destroy(stream_);
    if (sink_) pw_proxy_destroy(sink_);
    stream_ = nullptr;
    sink_ = nullptr;
  }

 private:
  // On PipeWire's thread, with its lock held: the sink's Props as they are now, after any change.
  static void on_param(void* data, int /*seq*/, std::uint32_t id, std::uint32_t /*index*/,
                       std::uint32_t /*next*/, const spa_pod* param) {
    if (id != SPA_PARAM_Props) return;
    const auto level = volume_of(param);
    if (!level) return;
    auto* v = static_cast<SinkVolume*>(data);
    const std::lock_guard l(v->mutex);
    const auto users = v->echo.heard(*level);
    if (!users) return;
    v->wanted = *users;
    if (v->callback) v->callback(*users);
  }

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

  std::string label_;  // the sink's description: what the desktop shows
  std::shared_ptr<Session> session_;
  std::shared_ptr<SinkLatency> latency_;
  std::shared_ptr<SinkVolume> volume_;
  device::DeviceInfo info_;
  pw_proxy* sink_ = nullptr;
  spa_hook node_listener_{};
  pw_node_events node_events_{};
  pw_stream* stream_ = nullptr;
  spa_hook listener_{};
  pw_stream_events events_{};
  std::unique_ptr<FloatRing> ring_;
  posix::UniqueFd ready_;
  posix::UniqueFd wake_;
};

class PipeWireLoopback final : public source::LoopbackProvider,
                               public source::LatencyReporter,
                               public source::DesktopVolume {
 public:
  explicit PipeWireLoopback(std::shared_ptr<Session> s) : session_(std::move(s)) {}
  Result<std::unique_ptr<device::CaptureDevice>> open_loopback(const std::string& label) override {
    return std::unique_ptr<device::CaptureDevice>(
        std::make_unique<LoopbackCapture>(session_, latency_, volume_, label));
  }
  void set(double gain) override {
    const Session::Lock lock(*session_);
    const std::lock_guard l(volume_->mutex);
    volume_->wanted = gain;
    if (!volume_->node) return;
    volume_->echo.sent(gain);
    volume_->apply_locked();
  }
  void on_change(std::function<void(double)> callback) override {
    // Without the PipeWire lock: on_param() holds it and then this mutex, so this waits for a call in
    // progress and none starts after it.
    const std::lock_guard l(volume_->mutex);
    volume_->callback = std::move(callback);
  }
  void report(Duration latency) override {
    const Session::Lock lock(*session_);
    const std::lock_guard l(latency_->mutex);
    latency_->ns = latency.count();
    latency_->apply_locked();
  }

 private:
  std::shared_ptr<Session> session_;
  std::shared_ptr<SinkLatency> latency_ = std::make_shared<SinkLatency>();
  std::shared_ptr<SinkVolume> volume_ = std::make_shared<SinkVolume>();
};

}  // namespace

Result<std::shared_ptr<Session>> connect(util::Clock& clock) {
  auto s = std::make_shared<Session>(clock);
  if (auto st = s->start(); !st) return st.error();
  return s;
}

std::unique_ptr<source::LoopbackProvider> make_loopback(std::shared_ptr<Session> session) {
  return std::make_unique<PipeWireLoopback>(std::move(session));
}

source::LatencyReporter* latency_reporter(source::LoopbackProvider& loopback) {
  return dynamic_cast<PipeWireLoopback*>(&loopback);
}

source::DesktopVolume* desktop_volume(source::LoopbackProvider& loopback) {
  return dynamic_cast<PipeWireLoopback*>(&loopback);
}

}  // namespace huysync::backends::pipewire
