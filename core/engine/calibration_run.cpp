#include "huysync/engine/calibration_run.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::engine {

CalibrationPlan room_plan(CalibrationPlan base) {
  base.sweep.f_start = 50.0;
  base.sweep.f_end = 16000.0;
  base.sweep.sweep = std::chrono::milliseconds(1000);
  base.repeats = 2;
  base.measure_response = true;
  return base;
}

CalibrationPlan quiet_plan(CalibrationPlan base) {
  base.sweep.sweep = std::chrono::milliseconds(4000);
  base.repeats = 2;
  base.max_spread_ms = 1.0;
  base.probe_gain = 0.06F;  // the sweep at 0.03 of full scale
  base.duck = 1.0F;         // the music plays on as it was
  base.analyzer.min_match = 0.02;
  // Only 20-30 dB above the floor, noise ripples near the peak can come within 10 dB of it and be taken
  // for an earlier arrival; 6 dB keeps them out (a reflection that loud is still not taken for the direct
  // sound, which it never precedes).
  base.analyzer.earliest_within_db = 6.0;
  return base;
}

CalibrationRun::CalibrationRun(Engine& engine, device::CaptureDevice& mic, util::Clock& clock,
                               std::vector<DeviceId> devices, CalibrationPlan plan)
    : engine_(engine), mic_(mic), clock_(clock), ids_(std::move(devices)), plan_(plan) {}

CalibrationRun::~CalibrationRun() { abort(); }

Status CalibrationRun::start() {
  if (ids_.empty()) return Error{ErrorCode::kInvalidArgument, "no devices to calibrate"};
  if (plan_.repeats < 1 || plan_.repeats > 10) return Error{ErrorCode::kOutOfRange, "repeats must be 1..10"};
  device::StreamRequest req;
  req.channels = 1;
  auto fmt = mic_.open(req);
  if (!fmt) return fmt.error();
  // Honour whatever rate the microphone negotiated (finding 27).
  mic_rate_ = fmt->rate.as_double();
  if (fmt->channels == 0 || mic_rate_ < 8000.0) {
    mic_.close();
    return Error{ErrorCode::kUnsupported, "the microphone format is unusable"};
  }
  chunk_.assign(static_cast<std::size_t>(mic_rate_ / 10.0) * fmt->channels, 0.0F);
  reference_ = calibration::make_sweep(mic_rate_, plan_.sweep);
  probe_ = std::make_shared<const std::vector<float>>(
      calibration::make_probe(kInternalRate.as_double(), plan_.sweep));
  latency_before_.clear();
  skipped_.clear();
  for (const auto& id : ids_) {
    const auto o = engine_.output(id);
    latency_before_.push_back(o ? o->downstream_latency : Duration{0});
    if (!o) {
      skipped_.emplace_back("not in the group");
    } else if (o->state != OutputState::kLocked && o->state != OutputState::kDegraded) {
      skipped_.emplace_back("not playing in sync (" + std::string(to_string(o->state)) + ")");
    } else {
      skipped_.emplace_back();
    }
  }
  saved_gain_ = engine_.master_gain();
  (void)engine_.set_master_gain(saved_gain_ * plan_.duck);
  active_ = true;
  schedule_repeat(0);
  return ok_status();
}

void CalibrationRun::schedule_repeat(int r) {
  const sync::Schedule sched = engine_.schedule();
  const double rate = kInternalRate.as_double();
  const double interval = to_seconds(plan_.sweep.sweep + 2 * plan_.search_window + plan_.tail) * rate;
  const double offset = to_seconds(calibration::sweep_offset(plan_.sweep)) * rate;
  // Far enough ahead that no output has rendered this position yet: outputs render position p no earlier
  // than when the ingest position reaches p.
  const double base = sched.ingest_position(clock_.now()) + to_seconds(plan_.lead) * rate;
  std::size_t slot = 0;
  for (std::size_t i = 0; i < ids_.size(); ++i) {
    if (!skipped_[i].empty()) continue;
    const double start = base + static_cast<double>(slot++) * interval;
    if (engine_.schedule_probe(ids_[i], probe_, start, plan_.probe_gain)) {
      slots_.push_back(Slot{i, r, start + offset, sched.sound_time(start + offset)});
    }
    repeat_end_position_ = start + static_cast<double>(probe_->size());
  }
  scheduled_repeats_ = r + 1;
}

double CalibrationRun::progress() const noexcept {
  if (slots_.empty() || !have_start_) return 0.0;
  const double done = static_cast<double>(recording_.size()) / mic_rate_;
  const double need = to_seconds(slots_.back().expected - recording_start_) +
                      to_seconds(plan_.search_window + plan_.sweep.sweep);
  const double per_rep = need / static_cast<double>(scheduled_repeats_);
  return std::clamp(done / (per_rep * plan_.repeats), 0.0, 1.0);
}

Result<bool> CalibrationRun::step() {
  if (!active_) return Error{ErrorCode::kCancelled, "calibration is not running"};
  for (;;) {
    auto c = mic_.read(chunk_, Duration{0});
    if (!c) {
      failure_ = c.error().describe();
      return c.error();
    }
    if (c->frames == 0) break;
    if (!have_start_) {
      recording_start_ = c->first_frame_time;
      have_start_ = true;
    }
    if (c->measured_time != TimePoint{}) {
      stamps_.push_back(
          {static_cast<double>(recording_.size()), to_seconds(c->measured_time - recording_start_)});
    }
    if (recording_.size() > 0) {
      const TimePoint expected =
          recording_start_ + from_seconds(static_cast<double>(recording_.size()) / mic_rate_);
      const Duration gap = c->first_frame_time - expected;
      if (gap > std::chrono::milliseconds(2) || gap < -std::chrono::milliseconds(2)) {
        failure_ = "the microphone dropped audio";
        return Error{ErrorCode::kIo, failure_};
      }
    }
    // Keep the first channel (calibration needs one microphone).
    const std::size_t ch = chunk_.size() / static_cast<std::size_t>(mic_rate_ / 10.0);
    for (std::size_t i = 0; i < c->frames; ++i) recording_.push_back(chunk_[i * ch]);
  }
  const sync::Schedule sched = engine_.schedule();
  const double rate = kInternalRate.as_double();
  const double now_pos = sched.ingest_position(clock_.now());
  // Every output renders position p by the time the ingest position passes p + G.
  const double rendered = now_pos - to_seconds(sched.group_latency()) * rate - to_seconds(plan_.lead) * rate;
  if (scheduled_repeats_ < plan_.repeats && rendered > repeat_end_position_)
    schedule_repeat(scheduled_repeats_);
  if (scheduled_repeats_ < plan_.repeats || slots_.empty() || !have_start_)
    return slots_.empty() ? Result<bool>(true) : Result<bool>(false);
  const TimePoint need_until = slots_.back().expected + plan_.search_window + plan_.sweep.sweep + plan_.tail;
  const TimePoint have_until =
      recording_start_ + from_seconds(static_cast<double>(recording_.size()) / mic_rate_);
  return have_until >= need_until;
}

void CalibrationRun::restore() {
  if (!active_) return;
  active_ = false;
  (void)engine_.set_master_gain(saved_gain_);
  mic_.close();
}

void CalibrationRun::abort() { restore(); }

CalibrationReport CalibrationRun::finish() {
  restore();
  CalibrationReport report;
  report.mic_rate = mic_rate_;
  report.error = failure_;
  // Where the recording's samples are in host time: one line through every chunk's measurement (the
  // microphone's own clock is a few tens of ppm off, and each measurement jitters).
  const calibration::Timebase time = calibration::fit_timebase(stamps_, mic_rate_);
  for (std::size_t i = 0; i < ids_.size(); ++i) {
    DeviceCalibration d;
    d.id = ids_[i];
    d.latency_before = latency_before_.empty() ? Duration{0} : latency_before_[i];
    if (!skipped_.empty() && !skipped_[i].empty()) {
      d.reason = skipped_[i];
      report.devices.push_back(d);
      continue;
    }
    std::vector<calibration::Detection> reps;
    std::vector<calibration::Response> responses;
    double ptf = 0.0;
    for (const auto& s : slots_) {
      if (s.device != i) continue;
      // Seconds into the recording as the analyzer counts them (frames at the nominal rate).
      const double ws =
          time.frame_at(to_seconds(s.expected - plan_.search_window - recording_start_)) / mic_rate_;
      auto det = calibration::detect(recording_, mic_rate_, ws, 2.0 * to_seconds(plan_.search_window),
                                     reference_, plan_.analyzer);
      if (det.ok && plan_.measure_response) {
        responses.push_back(calibration::measure_response(recording_, mic_rate_, det.arrival_s, reference_,
                                                          plan_.sweep.f_start, plan_.sweep.f_end,
                                                          plan_.tail));
      }
      const bool found = det.ok || det.match > 0.0;
      if (found) {
        // Convert to the error against the schedule.
        det.arrival_s = to_seconds(recording_start_ - s.expected) + time.at(det.arrival_s * mic_rate_);
      }
      if (det.ok) ptf = std::max(ptf, det.peak_to_floor_db);
      d.repeats.push_back(
          {det.ok, found, found ? det.arrival_s * 1e3 : 0.0, det.match, det.peak_to_floor_db, det.reason});
      reps.push_back(det);
    }
    const auto c = calibration::combine(reps, plan_.max_spread_ms * 1e-3, plan_.repeats);
    d.valid_repeats = c.valid;
    if (plan_.measure_response) {
      d.response = calibration::average(responses);
      if (d.response.ok) d.level_db = calibration::level_db(d.response);
    }
    d.peak_to_floor_db = ptf;
    d.spread_ms = c.spread_s * 1e3;
    if (!failure_.empty()) {
      d.reason = failure_;
    } else if (c.ok) {
      d.ok = true;
      d.error_ms = c.value_s * 1e3;
      const Duration measured = d.latency_before + from_seconds(c.value_s);
      if (measured < Duration{0} || measured > sync::kMaxDownstreamLatency) {
        d.ok = false;
        d.reason = "measured latency out of range";
      } else {
        d.measured = measured;
      }
    } else {
      d.reason = c.reason;
    }
    report.ok = report.ok || d.ok;
    report.devices.push_back(d);
  }
  return report;
}

}  // namespace huysync::engine
