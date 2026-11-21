// A phone's microphone (P22): a paired phone, on HTTPS, records what the speakers play where the listener
// sits and streams it here, so a calibration or a room measurement is made at the seat.
//   MicFeed         one phone's stream: blocks of 16-bit 48 kHz mono, each with the time (on this computer's
//                   clock, as the phone's pings estimate it) its first sample was captured. The times are
//                   fitted to a straight line (least squares) and the samples are resampled onto this
//                   computer's clock along it, so the reader gets exact 48 kHz with contiguous times: the
//                   phone's drift is corrected and the jitter of its timestamps is not passed on. A gap of
//                   more than 50 ms before reading starts begins again; during reading it is an error.
//   PhoneMics       the phone that is listening now (the newest replaces the last) and a CaptureDevice
//                   over it for the calibrator.
// The phone's own input delay is the same for every speaker, so it cancels out of their offsets; the
// absolute figures are anchored to an output whose latency is known (api::anchor_seat).
// Wire format of a block: "HMIC", version 1, channels 1, two zero bytes, the capture time of the first
// sample in nanoseconds (i64 LE), then int16 LE samples.
// Thread-safety: MicFeed is fed by the web server's thread and read by one calibration job; it locks (not
// real-time code). PhoneMics may be used from any thread.
#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "huysync/device/capture_device.hpp"
#include "huysync/util/clock.hpp"

#include "stream_endpoint.hpp"

namespace huysync::backends::webaudio {

inline constexpr double kMicRate = 48000.0;
inline constexpr std::size_t kMicHeaderBytes = 16;
inline constexpr std::size_t kMicMaxFrames = 48000 * 60;  // a minute waiting, at most

struct MicBlock {
  std::int64_t first_ns = 0;
  std::vector<float> samples;
};

std::string pack_mic(std::int64_t first_ns, std::span<const float> mono);
std::optional<MicBlock> parse_mic(std::string_view bytes);

class MicFeed final : public StreamEndpoint {
 public:
  explicit MicFeed(util::Clock& clock);

  // Web server thread.
  void on_text(std::string_view message, std::string& reply) override;  // clock pings
  void on_binary(std::string_view message) override;
  bool next_block(std::string& payload) override {
    (void)payload;
    return false;
  }
  void closed() override;

  // The calibration job: up to out.size() samples, waiting for some until `timeout` of clock time. An error
  // once the phone has gone and nothing is left.
  Result<device::CaptureChunk> read(std::span<float> out, Duration timeout);
  // Drops what has arrived so far: a measurement starts from what the phone hears after it begins.
  void discard();
  [[nodiscard]] bool connected() const;

 private:
  // Capture time against frame number: the nominal 48 kHz plus a least-squares correction (offset and
  // drift, the drift clamped to 500 ppm).
  struct Fit {
    std::int64_t origin_ns = 0;
    double n = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    void add(double frame, std::int64_t ns);
    [[nodiscard]] std::pair<double, double> coefficients() const;  // (offset ns, ns per frame beyond nominal)
    [[nodiscard]] double at(double frame) const;                   // ns since origin_ns
    [[nodiscard]] double frame_at(double ns_since_origin) const;
  };

  util::Clock& clock_;
  std::unique_ptr<util::Waiter> waiter_;
  mutable std::mutex mutex_;
  bool connected_ = true;
  bool broken_ = false;  // a gap while being read
  Fit fit_;
  std::deque<float> samples_;  // the phone's, from frame base_ on
  std::int64_t base_ = 0;
  std::int64_t received_ = 0;  // frames received since the fit began (base_ + samples_.size())
  bool reading_ = false;
  double start_ = 0;           // ns since fit_.origin_ns of the first sample handed out
  std::int64_t produced_ = 0;  // samples handed out since start_
};

class PhoneMics {
 public:
  explicit PhoneMics(util::Clock& clock) : clock_(clock) {}
  // Web server thread: a phone opened its microphone.
  std::shared_ptr<MicFeed> attach();
  // The calibrator: the phone listening now, or an error saying how to start one.
  Result<std::unique_ptr<device::CaptureDevice>> open();
  [[nodiscard]] bool listening() const;

 private:
  util::Clock& clock_;
  mutable std::mutex mutex_;
  std::weak_ptr<MicFeed> current_;
};

}  // namespace huysync::backends::webaudio
