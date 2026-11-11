#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

#include "huysync/sync/delay_locked_loop.hpp"
#include "huysync/sync/ingest_rate_controller.hpp"
#include "huysync/sync/schedule.hpp"
#include "huysync/sync/sync_controller.hpp"
#include "huysync/sync/timing_model.hpp"

using namespace huysync;
using namespace huysync::sync;
using namespace std::chrono_literals;

namespace {

// One output, modelled at 10 ms periods: a device consuming at its true rate, a DLL fed by timestamps with
// jitter and a coarse hardware pointer, the controller, and an ideal resampler. Truth is computed from the
// model; the controller only sees what an output thread would see.
class LoopSim {
 public:
  LoopSim(double ppm, double initial_error_s, std::uint32_t seed = 7, double granularity = 64.0)
      : f_(48000.0 * (1.0 + ppm * 1e-6)), granularity_(granularity), rng_(seed), jitter_(-0.5e-3, 0.5e-3) {
    // Place the first timeline position so the true error starts at initial_error_s.
    pos_ = (t_start_ + latency_ - to_seconds(group_)) * 48000.0 - initial_error_s * 48000.0;
  }

  void step() {
    t_ += 0.01;
    const double consumed = (t_ - t_start_) * f_;
    const double reported = std::floor(consumed / granularity_) * granularity_;  // coarse hardware pointer
    const double t_report = t_start_ + reported / f_ + jitter_(rng_);
    dll_.update(static_cast<std::int64_t>(reported), TimePoint{from_seconds(t_report)});
    const double queued = written_ - consumed;
    const double want = 0.04 * f_ - queued;  // hold 40 ms queued
    const auto k = static_cast<std::int64_t>(std::max(0.0, want));
    const double ratio = 48000.0 * dll_.seconds_per_frame() * (1.0 + trim_);
    pos_ += static_cast<double>(k) * ratio;
    written_ += static_cast<double>(k);
    max_abs_trim_ = std::max(max_abs_trim_, std::abs(trim_));

    last_measured_ = measured_error();
    if (dll_.locked()) {
      const auto d = ctl_.update(from_seconds(last_measured_), 10ms, false);
      trim_ = d.trim;
      if (d.seek_frames) {
        pos_ += *d.seek_frames;
        ++resyncs_;
      }
    }
  }

  double measured_error() const {
    OutputTiming t;
    t.valid = true;
    t.ref_frame = dll_.reference_frame();
    t.ref_time_ns = dll_.reference_time().time_since_epoch().count();
    t.seconds_per_frame = dll_.seconds_per_frame();
    t.frames_written = static_cast<std::int64_t>(written_);
    t.next_position = pos_;
    return to_seconds(sync_error(t, from_seconds(latency_), schedule_));
  }
  double true_error() const {
    const double sound = t_start_ + written_ / f_ + latency_;
    return sound - to_seconds(schedule_.sound_time(pos_));
  }
  void shift(double seconds) { pos_ -= seconds * 48000.0; }  // makes the output late by `seconds`

  double t() const { return t_; }
  int resyncs() const { return resyncs_; }
  double max_abs_trim() const { return max_abs_trim_; }
  double trim() const { return trim_; }
  const SyncController& controller() const { return ctl_; }

 private:
  double f_;
  double granularity_;
  double t_start_ = 1.0;
  double t_ = 1.0;
  double latency_ = 0.15;
  Duration group_ = 300ms;
  Schedule schedule_{TimePoint{}, 300ms};
  DelayLockedLoop dll_{SampleRate{48000}};
  SyncController ctl_;
  std::mt19937 rng_;
  std::uniform_real_distribution<double> jitter_;
  double written_ = 0.0;
  double pos_ = 0.0;
  double trim_ = 0.0;
  double max_abs_trim_ = 0.0;
  double last_measured_ = 0.0;
  int resyncs_ = 0;
};

}  // namespace

TEST_CASE("controller converges from 30 ms within the catch-up time", "[sync]") {
  // Catch-up authority 0.5 % closes 30 ms in 6 s; allow 3 s for lock and the final approach.
  for (double ppm : {0.0, 150.0, -150.0}) {
    LoopSim sim(ppm, 0.030);
    double converged_at = -1.0;
    double min_after = 1.0;
    for (int i = 0; i < 3000; ++i) {  // 30 s
      sim.step();
      if (converged_at < 0 && std::abs(sim.true_error()) < 1e-3) converged_at = sim.t() - 1.0;
      if (converged_at >= 0) min_after = std::min(min_after, sim.true_error());
    }
    INFO("ppm " << ppm << " converged after " << converged_at << " s, final " << sim.true_error() * 1e3
                << " ms");
    REQUIRE(converged_at >= 0.0);
    REQUIRE(converged_at < 9.0);
    REQUIRE(std::abs(sim.true_error()) < 0.5e-3);
    REQUIRE(min_after > -1.0e-3);  // overshoot past the target stays under 1 ms
    REQUIRE(sim.resyncs() == 0);
    REQUIRE(sim.max_abs_trim() <= sim.controller().config().catchup_limit + 1e-12);
  }
}

TEST_CASE("controller holds steady state under 0.5 ms with jitter", "[sync]") {
  LoopSim sim(80.0, 0.0, 7, 1.0);
  double worst = 0.0;
  for (int i = 0; i < 6000; ++i) {  // 60 s
    sim.step();
    if (sim.t() > 11.0) worst = std::max(worst, std::abs(sim.true_error()));
  }
  INFO("worst steady error " << worst * 1e3 << " ms");
  REQUIRE(worst < 0.5e-3);
}

TEST_CASE("a coarse hardware pointer biases the estimate by at most one step", "[sync]") {
  // A pointer that advances in 64-frame steps under-reports consumption by 32 frames on average (0.67 ms).
  // This is a property of the measurement, not of the loop; calibration removes it per device.
  LoopSim sim(0.0, 0.0, 7, 64.0);
  double sum = 0.0;
  int n = 0;
  for (int i = 0; i < 6000; ++i) {
    sim.step();
    if (sim.t() > 11.0) {
      sum += sim.true_error();
      ++n;
    }
  }
  const double bias = sum / n;
  INFO("mean bias " << bias * 1e3 << " ms");
  REQUIRE(std::abs(bias) < 64.0 / 48000.0);
}

TEST_CASE("a 200 ms step causes exactly one hard resync", "[sync]") {
  LoopSim sim(0.0, 0.0);
  for (int i = 0; i < 300; ++i) sim.step();
  REQUIRE(sim.resyncs() == 0);
  sim.shift(0.200);
  for (int i = 0; i < 1000; ++i) sim.step();
  REQUIRE(sim.resyncs() == 1);
  REQUIRE(std::abs(sim.true_error()) < 1e-3);
}

TEST_CASE("controller bands follow the documented thresholds", "[sync]") {
  SyncController c;
  REQUIRE(c.update(200us, 10ms, false).band == ControlBand::kHold);
  const auto trim = c.update(1ms, 10ms, false);
  REQUIRE(trim.band == ControlBand::kTrim);
  REQUIRE(trim.trim > 0.0);
  REQUIRE(trim.trim <= 0.001);
  const auto catchup = c.update(20ms, 10ms, false);
  REQUIRE(catchup.band == ControlBand::kCatchUp);
  REQUIRE(catchup.trim == 0.005);
  const auto resync = c.update(-50ms, 10ms, false);
  REQUIRE(resync.band == ControlBand::kResync);
  REQUIRE(*resync.seek_frames == -2400.0);
  const auto underrun = c.update(1ms, 10ms, true);
  REQUIRE(underrun.band == ControlBand::kResync);
}

TEST_CASE("finding_20_controller_matches_estimator_bandwidth", "[sync][regression]") {
  // v12 corrected at 50 Hz on a value smoothed over 2 s, so corrections piled up before the measurement
  // moved. Here the error is computed for the next frame to be written, so a trim shows up in the very
  // next measurement, and the controller is no faster than the estimator that feeds it.
  SyncController c;
  DelayLockedLoop dll(SampleRate{48000});
  REQUIRE(c.bandwidth_hz() <= dll.config().lock_bandwidth_hz);
  REQUIRE(c.bandwidth_hz() < 1.0 / (2.0 * 0.01) / 10.0);  // well below the 100 Hz update rate's Nyquist

  LoopSim sim(0.0, 0.020);
  for (int i = 0; i < 200; ++i) sim.step();  // locked, correcting
  const double before = sim.measured_error();
  const double trim = sim.trim();
  sim.step();
  const double after = sim.measured_error();
  // One 10 ms period at `trim` moves the measured error by about trim * 10 ms, at once.
  REQUIRE(std::abs((before - after) - trim * 0.010) < 0.05e-3);

  // And the closed loop does not oscillate: the error crosses zero at most once.
  LoopSim sim2(0.0, 0.025);
  int crossings = 0;
  double prev = sim2.true_error();
  for (int i = 0; i < 3000; ++i) {
    sim2.step();
    const double e = sim2.true_error();
    if (std::abs(e) > 0.6e-3 && std::abs(prev) > 0.6e-3 && (e > 0) != (prev > 0)) ++crossings;
    if (std::abs(e) > 0.6e-3) prev = e;
  }
  REQUIRE(crossings <= 1);
}

TEST_CASE("finding_21_no_per_device_jumps_for_common_error", "[sync][regression]") {
  // A source running 100 ppm fast is the error common to every output. It is absorbed once, smoothly, by
  // the ingest controller; the trim never jumps and the buffer stays near its target.
  IngestRateController ingest;
  std::mt19937 rng(42);
  std::uniform_real_distribution<double> burst(-0.008, 0.008);  // network delivery jitter
  const double ppm = 100e-6;
  double fill = to_seconds(ingest.config().target_fill);
  double prev_trim = 0.0;
  double max_step = 0.0;
  double worst_fill_err = 0.0;
  double trim_sum = 0.0;
  int trim_n = 0;
  for (int i = 0; i < 24000; ++i) {  // 240 s at 10 ms
    // Source delivers (1 + ppm) seconds of audio per second; ingest consumes it at (1 + trim).
    fill += 0.01 * (ppm - ingest.trim());
    const double trim = ingest.update(from_seconds(fill + burst(rng)), 10ms);
    max_step = std::max(max_step, std::abs(trim - prev_trim));
    prev_trim = trim;
    if (i > 12000) {
      worst_fill_err = std::max(worst_fill_err, std::abs(fill - to_seconds(ingest.config().target_fill)));
      trim_sum += trim;
      ++trim_n;
    }
  }
  const double mean_trim = trim_sum / trim_n;
  INFO("mean trim " << mean_trim * 1e6 << " ppm, max step " << max_step * 1e6 << " ppm, worst fill error "
                    << worst_fill_err * 1e3 << " ms");
  REQUIRE(std::abs(mean_trim - ppm) < 10e-6);
  REQUIRE(max_step < 50e-6);
  REQUIRE(worst_fill_err < 3e-3);

  // The output controllers do not see the source at all: two outputs with identical device conditions make
  // identical decisions and never resync, whatever the source does.
  LoopSim a(30.0, 0.0, 9);
  LoopSim b(30.0, 0.0, 9);
  for (int i = 0; i < 2000; ++i) {
    a.step();
    b.step();
    REQUIRE(a.trim() == b.trim());
  }
  REQUIRE(a.resyncs() == 0);
}
