#include "huysync/api/acoustic_calibrator.hpp"

namespace huysync::api {

AcousticCalibrator::AcousticCalibrator(engine::Engine& engine, util::Clock& clock, MicFactory mic,
                                       engine::CalibrationPlan plan, Idle idle)
    : engine_(engine), clock_(clock), mic_(std::move(mic)), plan_(plan), idle_(std::move(idle)) {
  if (!idle_) {
    waiter_ = clock.make_waiter();
    idle_ = [this](Duration d) { waiter_->wait_until(clock_.now() + d); };
  }
}

Json AcousticCalibrator::to_json(const engine::CalibrationReport& r, std::string_view kind) {
  Json devices = Json::array();
  for (const auto& d : r.devices) {
    Json j{{"id", d.id.str()},
           {"ok", d.ok},
           {"latency_before_ms", to_ms(d.latency_before)},
           {"error_ms", d.error_ms},
           {"spread_ms", d.spread_ms},
           {"peak_to_floor_db", d.peak_to_floor_db},
           {"valid_repeats", d.valid_repeats},
           {"reason", d.reason}};
    if (d.ok) j["measured_ms"] = to_ms(d.measured);
    Json reps = Json::array();
    for (const auto& rep : d.repeats) {
      Json rj{{"ok", rep.ok}, {"match", rep.match}, {"peak_to_floor_db", rep.peak_to_floor_db}};
      if (rep.found) rj["error_ms"] = rep.error_ms;
      if (!rep.reason.empty()) rj["reason"] = rep.reason;
      reps.push_back(std::move(rj));
    }
    j["repeats"] = std::move(reps);
    if (d.response.ok) {
      j["response"] = Json{{"hz", d.response.hz}, {"db", d.response.db}};
      j["level_db"] = d.level_db;
    }
    devices.push_back(std::move(j));
  }
  return Json{{"kind", std::string(kind)},
              {"ok", r.ok},
              {"mic_rate", r.mic_rate},
              {"error", r.error},
              {"devices", devices}};
}

Result<Json> AcousticCalibrator::run(JobContext& job, std::vector<DeviceId> devices,
                                     engine::CalibrationPlan plan, std::string_view kind,
                                     std::string_view mic_name) {
  if (devices.empty()) {
    for (const auto& o : engine_.outputs()) devices.push_back(o.id);
  }
  if (devices.empty()) return Error{ErrorCode::kInvalidArgument, "the group is empty"};
  // Outputs that were just added are still priming; give them a moment to lock before measuring.
  const TimePoint lock_deadline = clock_.now() + std::chrono::seconds(10);
  auto all_playing = [&] {
    for (const auto& id : devices) {
      const auto o = engine_.output(id);
      if (o && o->state != engine::OutputState::kLocked && o->state != engine::OutputState::kDegraded)
        return false;
    }
    return true;
  };
  while (!all_playing() && clock_.now() < lock_deadline) {
    if (job.cancelled()) return Error{ErrorCode::kCancelled, "calibration cancelled"};
    job.progress(0.0, "waiting for outputs to lock");
    idle_(std::chrono::milliseconds(50));
  }
  auto mic = mic_(mic_name);
  if (!mic) return mic.error();
  engine::CalibrationRun run(engine_, **mic, clock_, devices, plan);
  if (auto s = run.start(); !s) return s.error();
  job.progress(0.0, "playing test sweeps");
  // Generous upper bound: repeats x speakers x one second, plus margins.
  const TimePoint deadline =
      clock_.now() + std::chrono::seconds(10 + 3 * plan.repeats * static_cast<int>(devices.size()));
  for (;;) {
    if (job.cancelled()) {
      run.abort();
      return Error{ErrorCode::kCancelled, "calibration cancelled"};
    }
    auto done = run.step();
    if (!done) {
      run.abort();
      return done.error();
    }
    if (*done) break;
    if (clock_.now() > deadline) {
      run.abort();
      return Error{ErrorCode::kTimeout, "calibration did not finish"};
    }
    job.progress(run.progress(), "recording");
    idle_(std::chrono::milliseconds(20));
  }
  const auto report = run.finish();
  Json j = to_json(report, kind);
  j["mic"] = mic_name.empty() ? "computer" : std::string(mic_name);
  {
    const std::lock_guard lock(mutex_);
    last_ = j;
  }
  return j;
}

Result<Json> AcousticCalibrator::calibrate(JobContext& job, const std::vector<DeviceId>& devices,
                                           std::string_view mic) {
  return run(job, devices, plan_, "calibration", mic);
}

Result<Json> AcousticCalibrator::verify(JobContext& job, const DeviceId& device) {
  engine::CalibrationPlan p = plan_;
  p.repeats = 1;  // one sweep: a quick check after a reconnect
  return run(job, {device}, p, "verify", "");
}

Result<Json> AcousticCalibrator::check(JobContext& job, const DeviceId& device) {
  return run(job, {device}, engine::quiet_plan(plan_), "check", "");
}

Result<Json> AcousticCalibrator::measure_room(JobContext& job, const std::vector<DeviceId>& devices,
                                              std::string_view mic) {
  return run(job, devices, engine::room_plan(plan_), "room", mic);
}

void AcousticCalibrator::replace_last_report(const Json& report) {
  const std::lock_guard lock(mutex_);
  last_ = report;
}

Result<Json> AcousticCalibrator::last_report() const {
  const std::lock_guard lock(mutex_);
  if (!last_) return Error{ErrorCode::kNotFound, "no calibration has run yet"};
  return *last_;
}

}  // namespace huysync::api
