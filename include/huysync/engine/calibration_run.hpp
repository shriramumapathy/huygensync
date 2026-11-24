// CalibrationRun: one acoustic measurement of a group (architecture section 7, "The procedure").
//   1. The programme is ducked (about -16 dB) for the duration.
//   2. For each repeat, every speaker gets the same probe (pilot noise, then the sweep) scheduled on the
//      master timeline, staggered so their search windows never overlap. The probe is mixed in after the
//      speaker's DSP chain, so it travels the path music does.
//   3. One continuous recording from the capture device covers all of them.
//   4. Because each output is already steered to sound timeline position P at schedule.sound_time(P)
//      given its current latency estimate L, a sweep arriving e seconds after that time means the true
//      latency is L + e (e includes sound travel to the listening position, which is what we align, and a
//      microphone-path constant that is the same for every speaker).
//   5. Each speaker's repeats go through the confidence gate; a speaker that fails is reported and left
//      unchanged.
// The run is stepped: call step() until it returns true, then finish(). It never blocks.
// Thread-safety: one thread drives a run. It calls Engine control methods, which are serialised inside
// the engine.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "huysync/calibration/analyzer.hpp"
#include "huysync/calibration/response.hpp"
#include "huysync/calibration/sweep.hpp"
#include "huysync/calibration/timebase.hpp"
#include "huysync/device/capture_device.hpp"
#include "huysync/engine/engine.hpp"

namespace huysync::engine {

struct CalibrationPlan {
  calibration::SweepConfig sweep{};
  calibration::AnalyzerConfig analyzer{};
  Duration search_window = std::chrono::milliseconds(300);  // +/- around the expected arrival
  Duration tail = std::chrono::milliseconds(150);
  Duration lead = std::chrono::milliseconds(200);  // scheduling margin ahead of rendering
  int repeats = 3;
  double max_spread_ms = 2.0;
  float probe_gain = 1.0F;
  float duck = 0.15F;  // programme gain during the run
  // Also measure each speaker's frequency response and level (room correction). Needs a sweep that
  // covers the band to correct; see room_plan().
  bool measure_response = false;
};

// The plan for room correction: a one-second sweep from 50 Hz to 16 kHz, measured twice.
CalibrationPlan room_plan(CalibrationPlan base = {});

// The plan for a quiet check while music plays (P23): two four-second sweeps about 24 dB under the
// programme, which is not turned down. Correlating over four seconds lifts the sweep out of the music; the
// shape-match gate is lowered to what a sweep under music can reach, the earliest-peak window narrowed to
// 6 dB so noise near the peak is not taken for it, and both sweeps must agree within 1 ms instead.
CalibrationPlan quiet_plan(CalibrationPlan base = {});

// One sweep's result for one device, kept so a failed measurement says why: where its arrival was (against
// the schedule), how much it looked like the sweep, and how far it stood above the noise.
struct RepeatResult {
  bool ok = false;
  bool found = false;     // an arrival was located (it may still have been rejected)
  double error_ms = 0.0;  // when found: against the schedule, as DeviceCalibration::error_ms
  double match = 0.0;
  double peak_to_floor_db = 0.0;
  std::string reason;
};

struct DeviceCalibration {
  DeviceId id;
  bool ok = false;
  Duration latency_before{0};  // the engine's estimate when the run started
  Duration measured{0};        // latency_before + error, when ok
  double error_ms = 0.0;
  double spread_ms = 0.0;
  double peak_to_floor_db = 0.0;
  int valid_repeats = 0;
  std::string reason;
  calibration::Response response;  // when the plan asked for it and the sweep was found
  double level_db = 0.0;           // calibration::level_db(response)
  std::vector<RepeatResult> repeats;
};

struct CalibrationReport {
  bool ok = false;  // at least one device measured
  std::vector<DeviceCalibration> devices;
  double mic_rate = 0.0;
  std::string error;
};

class CalibrationRun {
 public:
  CalibrationRun(Engine& engine, device::CaptureDevice& mic, util::Clock& clock,
                 std::vector<DeviceId> devices, CalibrationPlan plan = {});
  ~CalibrationRun();
  CalibrationRun(const CalibrationRun&) = delete;
  CalibrationRun& operator=(const CalibrationRun&) = delete;

  Status start();
  // Captures what the microphone has and schedules the next repeat when it is safe to. Returns true when
  // the recording covers every search window.
  Result<bool> step();
  [[nodiscard]] double progress() const noexcept;
  CalibrationReport finish();
  void abort();

 private:
  struct Slot {
    std::size_t device;
    int repeat;
    double sweep_position;  // timeline position of the first sweep sample
    TimePoint expected{};   // schedule.sound_time(sweep_position)
  };
  void schedule_repeat(int r);
  void restore();

  Engine& engine_;
  device::CaptureDevice& mic_;
  util::Clock& clock_;
  std::vector<DeviceId> ids_;
  std::vector<Duration> latency_before_;
  std::vector<std::string> skipped_;  // reason, empty if playing
  CalibrationPlan plan_;
  std::shared_ptr<const std::vector<float>> probe_;
  std::vector<float> reference_;
  std::vector<Slot> slots_;
  int scheduled_repeats_ = 0;
  double repeat_end_position_ = 0.0;
  bool active_ = false;
  float saved_gain_ = 1.0F;
  double mic_rate_ = 0.0;
  std::vector<float> recording_;
  std::vector<float> chunk_;
  TimePoint recording_start_{};
  bool have_start_ = false;
  std::vector<calibration::TimeStamp> stamps_;  // each chunk's measured time, seconds after recording_start_
  std::string failure_;
};

}  // namespace huysync::engine
