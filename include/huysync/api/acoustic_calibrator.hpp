// AcousticCalibrator: the API's CalibrationService, running an engine CalibrationRun inside a job.
// It opens the microphone through a factory (so the daemon picks the capture backend), steps the run while
// waiting on the injected clock, honours job cancellation, and returns a JSON report. Applying the results
// is the API's job (on the control thread), not this class's.
// Thread-safety: calibrate/verify run on the job thread one at a time; last_report from any thread.
#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <optional>

#include "huysync/api/services.hpp"
#include "huysync/device/capture_device.hpp"
#include "huysync/engine/calibration_run.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::api {

class AcousticCalibrator final : public CalibrationService {
 public:
  // Opens the named microphone ("" this computer's, "phone").
  using MicFactory = std::function<Result<std::unique_ptr<device::CaptureDevice>>(std::string_view mic)>;
  // Waits for roughly `d` of clock time. The default sleeps on a clock waiter; deterministic tests pass a
  // function that steps the simulation instead.
  using Idle = std::function<void(Duration)>;

  AcousticCalibrator(engine::Engine& engine, util::Clock& clock, MicFactory mic,
                     engine::CalibrationPlan plan = {}, Idle idle = {});

  Result<Json> calibrate(JobContext& job, const std::vector<DeviceId>& devices,
                         std::string_view mic) override;
  Result<Json> verify(JobContext& job, const DeviceId& device) override;
  Result<Json> check(JobContext& job, const DeviceId& device) override;
  Result<Json> measure_room(JobContext& job, const std::vector<DeviceId>& devices,
                            std::string_view mic) override;
  [[nodiscard]] Result<Json> last_report() const override;
  void replace_last_report(const Json& report) override;

  static Json to_json(const engine::CalibrationReport& r, std::string_view kind);

 private:
  Result<Json> run(JobContext& job, std::vector<DeviceId> devices, engine::CalibrationPlan plan,
                   std::string_view kind, std::string_view mic);

  engine::Engine& engine_;
  util::Clock& clock_;
  MicFactory mic_;
  engine::CalibrationPlan plan_;
  Idle idle_;
  std::unique_ptr<util::Waiter> waiter_;
  mutable std::mutex mutex_;
  std::optional<Json> last_;
};

}  // namespace huysync::api
