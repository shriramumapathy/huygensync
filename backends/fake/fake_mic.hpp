// FakeMic: a simulated room. Each FakeOutput's sound log is heard through its own impulse response (a
// propagation delay plus reflections, which may be louder than the direct path), then summed with
// seeded noise, optionally low-passed (a cheap microphone) and clipped at full scale (a gain set too high).
// It records at its own rate (e.g. 44.1 kHz) and timestamps exactly by host time, so a calibration run
// against it can be checked against the configured truth.
// Thread-safety: deterministic tests only (reads the FakeOutputs' logs on the same thread that steps them).
#pragma once

#include <memory>
#include <random>
#include <vector>

#include "huysync/device/capture_device.hpp"
#include "huysync/dsp/biquad_eq.hpp"

#include "fake/fake_output.hpp"

namespace huysync::backends::fake {

struct RoomPath {
  Duration delay{0};  // added to the propagation delay
  float gain = 1.0F;
};

struct RoomSource {
  const FakeOutput* output = nullptr;
  // Keeps `output` alive while the microphone records, when its owner may let it go meanwhile (the
  // daemon's engine removing an output during a measurement). Tests that own their outputs leave it empty.
  std::shared_ptr<const FakeOutput> keep;
  double distance_m = 2.0;          // 2.9 ms per metre
  std::vector<RoomPath> paths{{}};  // the direct path first; add reflections after it
  // The speaker's and the room's frequency response, as filters (a bass hump, a dull top); none: flat.
  dsp::EqSettings colour{};
};

struct FakeMicConfig {
  device::DeviceInfo info;
  double rate = 48000.0;
  float input_gain = 1.0F;
  double noise_rms = 1e-4;
  double lowpass_hz = 0.0;  // 0: none
  // Hear the outputs band-limited (FakeOutput::heard): needed to measure a frequency response, ten times
  // slower; latency tests only need arrival times and leave it off.
  bool band_limited = false;
  std::uint32_t seed = 11;
  // Record only what every source's log has settled (FakeOutput::settled_until), for outputs played by
  // their own threads in real time: a late output thread then delays the recording instead of putting
  // silence in it. Deterministic tests step the outputs before reading and leave it off.
  bool wait_for_outputs = false;
  std::vector<RoomSource> sources;
  // Its sample clock against the host's: samples come `clock_ppm` faster than `rate` says, and each chunk's
  // measured time (CaptureChunk::measured_time) is off by up to `stamp_jitter` either way.
  double clock_ppm = 0.0;
  Duration stamp_jitter{0};
};

class FakeMic final : public device::CaptureDevice {
 public:
  FakeMic(FakeMicConfig config, util::Clock& clock);
  [[nodiscard]] const device::DeviceInfo& info() const noexcept override { return config_.info; }
  Result<device::StreamFormat> open(const device::StreamRequest& request) override;
  Result<device::CaptureChunk> read(std::span<float> out, Duration timeout) override;
  void close() override;
  void add_source(RoomSource s);
  [[nodiscard]] static Duration propagation(double metres) { return from_seconds(metres / 343.0); }

 private:
  [[nodiscard]] TimePoint recordable_until() const;

  FakeMicConfig config_;
  util::Clock& clock_;
  bool open_ = false;
  TimePoint start_{};
  std::int64_t produced_ = 0;
  std::mt19937 rng_;
  std::normal_distribution<double> noise_;
  std::uniform_real_distribution<double> jitter_{0.0, 1.0};
  dsp::BiquadEq lowpass_;
  std::vector<dsp::BiquadEq> colours_;  // one per source
};

}  // namespace huysync::backends::fake
