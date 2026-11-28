// UNTESTED: written on Linux, never compiled locally.
// huysyncd's side of the HuygenSync virtual audio driver (W5): the sound applications play into the
// "HuygenSync" output, read through \\.\HuygenSyncAudio, and the speakers' delay, told to the driver so it
// reports it to players. The checks on what the driver returns live in vad_logic (tested on Linux).
// clang-format off
#include <windows.h>
#include <winioctl.h>
// clang-format on

#include <algorithm>
#include <chrono>
#include <vector>

#include "../../driver/windows/huysync_vad/huysync_vad_ioctl.h"
#include "wasapi/vad_logic.hpp"
#include "wasapi/wasapi_backend.hpp"
#include "wasapi/wasapi_logic.hpp"

namespace huysync::backends::wasapi {

static_assert(sizeof(HUYSYNC_READ_HEADER) == kVadHeaderBytes, "the driver's read header changed");
static_assert(HUYSYNC_VAD_VERSION == kVadVersion && HUYSYNC_VAD_RATE == kVadRate &&
                  HUYSYNC_VAD_CHANNELS == kVadChannels,
              "the driver's protocol changed");

namespace {

struct HandleCloser {
  void operator()(HANDLE h) const noexcept {
    if (h != nullptr && h != INVALID_HANDLE_VALUE) CloseHandle(h);
  }
};
using UniqueHandle = std::unique_ptr<std::remove_pointer_t<HANDLE>, HandleCloser>;

UniqueHandle open_driver(DWORD access) {
  HANDLE h = CreateFileW(HUYSYNC_VAD_USER_PATH, access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  return UniqueHandle(h == INVALID_HANDLE_VALUE ? nullptr : h);
}

std::int64_t qpc_frequency() {
  LARGE_INTEGER f;
  QueryPerformanceFrequency(&f);
  return f.QuadPart;
}

// Performance-counter ticks to the 100 ns units qpc100ns_to_time takes, without overflowing.
std::uint64_t ticks_to_100ns(std::int64_t ticks, std::int64_t frequency) {
  const auto t = static_cast<std::uint64_t>(std::max<std::int64_t>(ticks, 0));
  const auto f = static_cast<std::uint64_t>(frequency);
  return (t / f) * 10'000'000ULL + (t % f) * 10'000'000ULL / f;
}

class VadCapture final : public device::CaptureDevice {
 public:
  VadCapture(UniqueHandle h, util::Clock& clock)
      : h_(std::move(h)), clock_(clock), frequency_(qpc_frequency()) {
    info_.id = DeviceId{"wasapi:huygensync"};
    info_.name = "HuygenSync";
    info_.kind = device::DeviceKind::kVirtual;
  }
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return info_; }

  Result<device::StreamFormat> open(const device::StreamRequest&) override {
    device::StreamFormat f;
    f.rate = SampleRate{kVadRate};
    f.channels = kVadChannels;
    f.sample = timeline::SampleFormat::kF32;
    f.buffer_size = Frames{kVadRate};  // the driver keeps at least a second
    f.period_size = Frames{kVadRate / 100};
    return f;
  }

  // Polls the driver (it never blocks) every few milliseconds until it has frames or `timeout` passes.
  Result<device::CaptureChunk> read(std::span<float> out, Duration timeout) override {
    const std::size_t max_frames = out.size() / kVadChannels;
    reply_.resize(kVadHeaderBytes + max_frames * kVadChannels * sizeof(float));
    const auto deadline = clock_.now() + timeout;
    for (;;) {
      DWORD returned = 0;
      if (!DeviceIoControl(h_.get(), IOCTL_HUYSYNC_READ, nullptr, 0, reply_.data(),
                           static_cast<DWORD>(reply_.size()), &returned, nullptr))
        return Error{ErrorCode::kDisconnected, "the HuygenSync driver stopped answering"};
      auto c = parse_vad_read(reply_, returned, out);
      if (!c) return c.error();
      if (c->frames > 0) {
        device::CaptureChunk chunk;
        chunk.frames = c->frames;
        const auto first = qpc100ns_to_time(ticks_to_100ns(vad_first_frame_qpc(*c, frequency_), frequency_));
        chunk.first_frame_time = first;
        chunk.measured_time = first;
        return chunk;
      }
      if (clock_.now() >= deadline) return device::CaptureChunk{};
      Sleep(5);  // polling a device that has no event; not synchronisation between threads
    }
  }

  void close() override {}

 private:
  UniqueHandle h_;
  util::Clock& clock_;
  std::int64_t frequency_;
  device::DeviceInfo info_;
  std::vector<std::byte> reply_;
};

class VadLoopback final : public source::LoopbackProvider {
 public:
  explicit VadLoopback(util::Clock& clock) : clock_(clock) {}
  Result<std::unique_ptr<device::CaptureDevice>> open_loopback(const std::string&) override {
    auto h = open_driver(GENERIC_READ);
    if (!h) return Error{ErrorCode::kUnavailable, "the HuygenSync driver is not installed"};
    return std::unique_ptr<device::CaptureDevice>(std::make_unique<VadCapture>(std::move(h), clock_));
  }

 private:
  util::Clock& clock_;
};

class VadLatency final : public source::LatencyReporter {
 public:
  void report(Duration latency) override {
    const std::lock_guard l(mutex_);
    if (!h_) h_ = open_driver(GENERIC_WRITE);
    if (!h_) return;  // not installed: players are told nothing, as before
    HUYSYNC_LATENCY in{};
    in.version = kVadVersion;
    in.latency_100ns = vad_latency_100ns(latency);
    DWORD returned = 0;
    if (!DeviceIoControl(h_.get(), IOCTL_HUYSYNC_SET_LATENCY, &in, sizeof(in), nullptr, 0, &returned,
                         nullptr))
      h_.reset();  // the device went away; open it again next time
  }

 private:
  std::mutex mutex_;
  UniqueHandle h_;
};

}  // namespace

bool vad_installed() { return static_cast<bool>(open_driver(GENERIC_READ)); }

std::unique_ptr<source::LoopbackProvider> make_vad_loopback(util::Clock& clock) {
  return std::make_unique<VadLoopback>(clock);
}

std::unique_ptr<source::LatencyReporter> make_vad_latency() { return std::make_unique<VadLatency>(); }

}  // namespace huysync::backends::wasapi
