// Guest phones as speakers (P21): a browser on a phone plays the group's sound through Web Audio.
//   StreamPeer       one connected browser. The output thread pushes frames into a lock-free queue; the web
//                    server's thread packs them into blocks (16-bit PCM, 48 kHz, stereo, numbered) and reads
//                    the browser's reports: which frame it has played, when, on this computer's clock (the
//                    browser keeps its clock matched to ours with pings).
//   WebAudioOutput   an OutputDevice over a peer. Its timing comes from those reports: written minus played
//                    is what is queued; the browser's jitter buffer (kLead) and its output latency are fixed
//                    delay. The engine's delay-locked loop follows the phone's clock like any device's.
//   GuestSpeakers    a DeviceProvider listing the connected browsers ("guest:<id>"), at most kMaxGuests.
// Wire format of a block: "HSPK", version 1, channels 2, generation (u16, a new one after each reopen),
// first frame (u64, from 0 in each generation), then interleaved int16 little-endian samples.
// Thread-safety: as each class says. HUYSYNC_RT marks what the output thread calls.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>

#include "huysync/device/output_device.hpp"
#include "huysync/util/clock.hpp"
#include "huysync/util/seqlock.hpp"
#include "huysync/util/spsc_queue.hpp"

#include "stream_endpoint.hpp"

namespace huysync::backends::webaudio {

inline constexpr std::uint32_t kRate = 48000;
inline constexpr std::size_t kBlockFrames = 960;                   // 20 ms
inline constexpr Duration kLead = std::chrono::milliseconds(150);  // the browser's jitter buffer
inline constexpr std::size_t kMaxGuests = 8;
inline constexpr std::size_t kHeaderBytes = 16;

struct PlayReport {
  bool valid = false;
  std::uint32_t generation = 0;
  std::int64_t played = 0;  // frames of that generation that have sounded
  std::int64_t at_ns = 0;   // when, on this computer's monotonic clock
  double latency_s = 0.0;   // the browser's output latency, beyond its own buffer
  std::uint64_t underruns = 0;
};

// One block on the wire. `stereo` is interleaved; samples beyond +-1 are clipped.
std::string pack_block(std::uint32_t generation, std::int64_t first_frame, std::span<const float> stereo);
// A report from the browser: {"t":"report","gen":G,"played":N,"at":NS,"lat":S,"under":U}. Anything malformed
// or out of range: nothing.
std::optional<PlayReport> parse_report(std::string_view json);
// A clock ping {"t":"ping","c":X} and its reply {"t":"pong","c":X,"d":<now ns>}; nothing for anything else.
std::optional<std::string> pong(std::string_view json, std::int64_t now_ns);

class StreamPeer final : public StreamEndpoint {
 public:
  StreamPeer(util::Clock& clock, std::string id, std::string name);

  // Output thread. Frames pushed now, up to the queue's space. HUYSYNC_RT
  std::size_t push(std::span<const float> stereo) noexcept;
  // A new generation: what follows starts again at frame 0 (the device was reopened). HUYSYNC_RT
  void begin(std::uint32_t generation) noexcept;
  [[nodiscard]] PlayReport report() const noexcept { return report_.load(); }  // HUYSYNC_RT
  [[nodiscard]] bool connected() const noexcept {
    return connected_.load(std::memory_order_acquire);
  }  // HUYSYNC_RT

  // Web server thread.
  void on_text(std::string_view message, std::string& reply) override;
  bool next_block(std::string& payload) override;
  void closed() override;

  [[nodiscard]] const std::string& id() const noexcept { return id_; }
  [[nodiscard]] const std::string& name() const noexcept { return name_; }
  // Called (web server thread) when the browser goes away; set by GuestSpeakers before the peer is used.
  std::function<void()> on_closed;

 private:
  struct Frame {
    float l = 0.0F;
    float r = 0.0F;
    std::uint32_t generation = 0;
  };
  util::Clock& clock_;
  std::string id_;
  std::string name_;
  util::SpscQueue<Frame> queue_;
  std::atomic<std::uint32_t> generation_{0};  // set by the output thread, tagged on each frame
  std::atomic<bool> connected_{true};
  util::SeqLock<PlayReport> report_;
  // Web server thread only.
  std::uint32_t sending_generation_ = 0;
  std::int64_t next_frame_ = 0;
  std::optional<Frame> held_;  // popped, but of the next generation: it starts the next block
  std::vector<float> scratch_;
};

// Where a guest's current connection is: a guest who reconnects gets a new peer in the same slot, and the
// output picks it up when it reopens.
struct PeerSlot {
  std::mutex mutex;
  std::shared_ptr<StreamPeer> peer;
  std::shared_ptr<StreamPeer> current() {
    const std::lock_guard lock(mutex);
    return peer;
  }
};

class WebAudioOutput final : public device::OutputDevice {
 public:
  WebAudioOutput(device::DeviceInfo info, std::shared_ptr<PeerSlot> slot, util::Clock& clock);
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }
  Result<device::StreamFormat> open(const device::StreamRequest& request) override;
  device::WaitResult wait_writable(Duration timeout) override;        // HUYSYNC_RT
  [[nodiscard]] device::TimingSnapshot timing() override;             // HUYSYNC_RT
  Result<std::size_t> write(std::span<const float> frames) override;  // HUYSYNC_RT
  void close() override {}
  void interrupt() noexcept override;  // HUYSYNC_RT

 private:
  [[nodiscard]] std::int64_t played(TimePoint now) const noexcept;
  [[nodiscard]] std::int64_t capacity() const noexcept { return capacity_; }

  device::DeviceInfo info_;
  std::shared_ptr<PeerSlot> slot_;
  std::shared_ptr<StreamPeer> peer_;  // the connection this opening plays to
  util::Clock& clock_;
  std::unique_ptr<util::Waiter> waiter_;
  std::atomic<bool> interrupted_{false};
  std::uint32_t generation_ = 0;
  std::int64_t written_ = 0;
  std::int64_t capacity_ = 0;  // lead + target + one period, in frames
  std::int64_t period_ = 0;
  std::int64_t lead_ = 0;
};

class GuestSpeakers final : public device::DeviceProvider {
 public:
  explicit GuestSpeakers(util::Clock& clock) : clock_(clock) {}
  [[nodiscard]] std::string_view name() const noexcept override { return "guest"; }
  std::vector<device::DeviceInfo> enumerate() override;
  device::Subscription on_change(device::DeviceCallback cb) override;
  std::unique_ptr<device::OutputDevice> create(const DeviceId& id) override;

  // Web server thread: a guest phone connected (it replaces an earlier connection of the same guest), or
  // nothing when kMaxGuests are already here.
  std::shared_ptr<StreamPeer> attach(const std::string& guest_id, const std::string& name);
  static std::string device_id(const std::string& guest_id) { return "guest:" + guest_id; }

 private:
  void notify(device::DeviceChange change, const device::DeviceInfo& info);
  device::DeviceInfo info_for(const StreamPeer& p) const;

  util::Clock& clock_;
  std::mutex mutex_;
  std::map<std::string, std::shared_ptr<PeerSlot>> slots_;  // by guest id
  std::map<int, device::DeviceCallback> callbacks_;
  int next_cb_ = 0;
};

}  // namespace huysync::backends::webaudio
