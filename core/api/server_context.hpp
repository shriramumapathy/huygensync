// Internal: what command handlers share. Lives inside ApiServer::Impl; used only on the control thread
// (handlers) or by jobs through executor->post().
#pragma once

#include <functional>
#include <limits>
#include <map>
#include <optional>

#include "huysync/api/command_executor.hpp"
#include "huysync/api/job_manager.hpp"
#include "huysync/api/params.hpp"
#include "huysync/api/services.hpp"
#include "huysync/api/telemetry_hub.hpp"
#include "huysync/engine/engine.hpp"
#include "huysync/sync/offset_store.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::api::detail {

struct ServerContext {
  engine::Engine& engine;
  util::Clock& clock;
  Services services;
  Duration default_latency{0};
  sync::OffsetStore offsets;  // absolute latencies and trims; the engine gets latency + trim
  CommandExecutor* executor = nullptr;
  JobManager* jobs = nullptr;
  TelemetryHub* telemetry = nullptr;
  std::function<void(const Json&)> broadcast;

  // Pushes latency + trim for one output into the engine (the single place this sum is formed).
  Status apply_latency(const DeviceId& id);
};

// Validated device id: 1..128 printable ASCII characters.
std::optional<DeviceId> read_device_id(ParamReader& r, std::string_view name = "id");

Json to_json(const engine::OutputStatus& o);
Json to_json(const engine::EngineStatus& s);
Json eq_to_json(const dsp::EqSettings& eq);
Result<dsp::EqSettings> eq_from_json(const Json& bands);

// Creates the device from whichever provider has it and adds it to the engine with latency + trim.
Status add_to_group(ServerContext& ctx, const DeviceId& id, std::optional<Duration> latency);

void register_engine_commands(CommandExecutor& ex, ServerContext& ctx);
void register_source_commands(CommandExecutor& ex, ServerContext& ctx);
void register_config_commands(CommandExecutor& ex, ServerContext& ctx);
void register_device_commands(CommandExecutor& ex, ServerContext& ctx);
void register_group_commands(CommandExecutor& ex, ServerContext& ctx);
void register_output_commands(CommandExecutor& ex, ServerContext& ctx);
void register_calibration_commands(CommandExecutor& ex, ServerContext& ctx);
void register_telemetry_commands(CommandExecutor& ex, ServerContext& ctx);

}  // namespace huysync::api::detail
