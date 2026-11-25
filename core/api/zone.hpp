// Internal: one zone, a group with its own engine and source. Everything the API server used to hold for
// its one group (the context the handlers work on, the command executor, jobs, telemetry, the tick) is a
// zone's; the server routes requests to zones and their events to the clients that talk to them.
// Thread-safety: as the parts. submit() and post() from any thread; the rest on the zone's executor.
#pragma once

#include <map>
#include <memory>
#include <string>

#include "huysync/api/api_server.hpp"
#include "huysync/api/spectrum.hpp"
#include "huysync/api/telemetry_hub.hpp"

#include "device_opener.hpp"
#include "server_context.hpp"

namespace huysync::api::detail {

class Zone {
 public:
  using Broadcast = std::function<void(const Json&)>;  // an event of this zone, to its clients
  using Send = std::function<void(ClientId, std::string)>;
  using HeldElsewhere = std::function<std::optional<std::string>(const DeviceId&)>;
  using ExtraCommands = std::function<void(CommandExecutor&, Zone&)>;

  Zone(std::string name, engine::Engine& engine, std::shared_ptr<engine::Engine> owned, util::Clock& clock,
       Services services, const ApiServerConfig& config, Broadcast broadcast, Send send, HeldElsewhere held,
       const ExtraCommands& extra);
  ~Zone();
  Zone(const Zone&) = delete;
  Zone& operator=(const Zone&) = delete;

  void start();
  void stop();
  std::size_t run_pending();
  void submit(ClientId c, std::string message, std::function<void(std::string)> reply);
  void forget_client(ClientId c);

  [[nodiscard]] const std::string& name() const noexcept { return name_; }
  [[nodiscard]] engine::Engine& engine() noexcept { return ctx_.engine; }
  [[nodiscard]] ServerContext& context() noexcept { return ctx_; }
  CommandExecutor& executor() noexcept { return executor_; }
  JobManager& jobs() noexcept { return jobs_; }

 private:
  Json snapshot(TimePoint now, bool spectrum);
  void tick(TimePoint now);

  std::string name_;
  std::shared_ptr<engine::Engine> owned_;  // declared first: destroyed last, after everything using it
  ServerContext ctx_;
  CommandExecutor executor_;
  JobManager jobs_;
  DeviceOpener opener_;  // after the executor: stopped and destroyed before it
  TelemetryHub telemetry_;
  SpectrumAnalyzer spectrum_;
  Send send_;
  std::map<DeviceId, engine::OutputState> last_state_;
  std::vector<device::Subscription> subscriptions_;
  bool stopped_ = true;
};

}  // namespace huysync::api::detail
