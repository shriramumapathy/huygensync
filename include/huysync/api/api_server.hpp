// ApiServer: wires transports to the command executor, the job manager and the telemetry hub, and
// registers every command group (engine, source, device, group, output, calibration, telemetry, job).
// Contract: all commands run on the control thread, one at a time. Device state changes, job progress and
// Bluetooth results are broadcast to every client as events.
// Thread-safety: start/stop/add_transport from the owner's thread; transports call the sink from theirs.
#pragma once

#include <functional>
#include <memory>

#include "huysync/api/command_executor.hpp"
#include "huysync/api/job_manager.hpp"
#include "huysync/api/remote_access.hpp"
#include "huysync/api/services.hpp"
#include "huysync/api/transport.hpp"
#include "huysync/engine/engine.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::api {

struct ApiServerConfig {
  bool threaded = true;  // false: deterministic, driven by run_pending()
  Duration tick = std::chrono::milliseconds(50);
  Duration default_unknown_latency = std::chrono::milliseconds(0);
  // Makes the engine of a new zone, started. Absent: only the "main" zone exists.
  std::function<Result<std::shared_ptr<engine::Engine>>()> make_engine;
  // The phone remote (P10): pairing and device tokens, and where phones reach this computer (whether it
  // listens on the network, its port, the addresses). Absent: remote.* say it is not available.
  RemoteAccess* remote = nullptr;
  std::function<Json()> remote_endpoint;
};

// Methods a client from another device (Transport::restricted) may not call.
bool restricted_method(std::string_view method) noexcept;

// The zone a request without one goes to, and the one the engine passed to the server plays.
inline constexpr const char* kMainZone = "main";
// 1..32 characters: lower-case letters, digits and '-'.
bool valid_zone_name(std::string_view name) noexcept;

class ApiServer {
 public:
  ApiServer(engine::Engine& engine, util::Clock& clock, Services services, ApiServerConfig config = {});
  ~ApiServer();
  ApiServer(const ApiServer&) = delete;
  ApiServer& operator=(const ApiServer&) = delete;

  // Must be called before start(). The server does not own the transport, which must outlive the server
  // unless stop() has been called first.
  void add_transport(Transport& transport);
  Status start();
  void stop();
  // Deterministic mode: run queued commands, jobs and the tick.
  std::size_t run_pending();

  CommandExecutor& executor();
  JobManager& jobs();
  [[nodiscard]] std::size_t clients() const;

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace huysync::api
