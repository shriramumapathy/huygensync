// Internal: what command handlers share. Lives inside ApiServer::Impl; used only on the control thread
// (handlers) or by jobs through executor->post().
#pragma once

#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>

#include "huysync/api/battery_watch.hpp"
#include "huysync/api/codec_governor.hpp"
#include "huysync/api/command_executor.hpp"
#include "huysync/api/group_sync.hpp"
#include "huysync/api/health.hpp"
#include "huysync/api/job_manager.hpp"
#include "huysync/api/params.hpp"
#include "huysync/api/self_heal.hpp"
#include "huysync/api/services.hpp"
#include "huysync/api/shortcuts.hpp"
#include "huysync/api/telemetry_hub.hpp"
#include "huysync/dsp/room_correction.hpp"
#include "huysync/engine/engine.hpp"
#include "huysync/sync/latency_estimator.hpp"
#include "huysync/sync/offset_store.hpp"
#include "huysync/util/clock.hpp"

#include "watch_session.hpp"

namespace huysync::api::detail {

// The sleep timer: the volume fades over `fade` before `at`, then the source stops.
struct SleepTimer {
  TimePoint at{};
  Duration fade{};
  double minutes = 0.0;
  bool fading = false;
  float volume = 1.0F;  // the group's volume when the fade began; put back at the end
};

// A scene being crossfaded to: gains, matrices and the volume move from where they were to the scene's
// over `length`; the rest is set at the start (equalisers and crossovers crossfade by themselves) and
// everything is set exactly at the end.
struct SceneTransition {
  struct Output {
    DeviceId id;
    dsp::ChainParams from;
    dsp::ChainParams to;
    Duration trim{0};
  };
  std::string name;
  TimePoint start{};
  Duration length{0};
  float volume_from = 1.0F;
  float volume_to = 1.0F;
  std::vector<Output> outputs;
};

struct ServerContext {
  ServerContext(engine::Engine& e, util::Clock& c, Services s, Duration unknown)
      : engine(e), clock(c), services(std::move(s)), default_latency(unknown) {}

  engine::Engine& engine;
  util::Clock& clock;
  Services services;
  Duration default_latency{0};
  sync::OffsetStore offsets;         // absolute latencies and trims; the engine gets latency + trim
  sync::LatencyEstimator estimator;  // where each base latency came from, and how sure we are
  CommandExecutor* executor = nullptr;
  JobManager* jobs = nullptr;
  // Finds and opens devices off the control thread (absent: add_to_group_async adds at once).
  class DeviceOpener* opener = nullptr;
  // Outputs on their way into the group (found and opened by the opener): shown as joining, refused as a
  // second add, and dropped instead of added if the group changed under them (group_epoch moved on: the
  // outputs were given back, a profile replaced the group) or the owner took them out meanwhile.
  struct Joining {
    std::string name;
    TimePoint since{};
    std::uint64_t epoch = 0;
    bool cancelled = false;
  };
  std::map<DeviceId, Joining> joining;
  std::uint64_t group_epoch = 0;
  TelemetryHub* telemetry = nullptr;
  std::function<void(const Json&)> broadcast;
  GroupKind group_kind = GroupKind::kSpeakers;
  bool auto_calibrate = true;     // measure the group when an unmeasured output joins it
  std::optional<JobId> auto_job;  // the last calibration started that way
  bool auto_join = true;          // an output the group had before joins again when it appears
  bool codec_auto = false;        // codec policy "auto": the governor picks Bluetooth codecs
  bool heal_enabled = false;      // [group] self_heal: quiet checks while music plays (P23)
  SelfHeal heal;
  std::optional<DeviceId> heal_listening;  // the output being checked; the microphone is on
  std::optional<Json> heal_last;           // the last check's outcome
  struct XrunWindow {
    std::uint64_t at_start = 0;
    TimePoint start{};
  };
  std::map<DeviceId, XrunWindow> heal_xruns;
  [[nodiscard]] Json heal_json() const;  // the state's group.self_heal: {enabled, listening?, last?}
  CodecGovernor codecs;
  std::set<DeviceId> codec_members;           // the Bluetooth speakers the governor saw last
  std::map<DeviceId, std::string> codec_why;  // why the governor chose what a speaker plays
  std::optional<JobId> last_calibration;      // the latest calibration job, to keep codecs still during it
  BatteryWatch battery;                       // thresholds from [group] battery_*
  ShortcutTable shortcuts;                    // from [shortcuts]
  struct BatteryFade {
    TimePoint from{};
    double gain = 1.0;  // what it played at, put back in what is remembered for its return
  };
  std::map<DeviceId, BatteryFade> battery_fades;  // fading out of the group, nearly empty
  std::set<DeviceId> battery_left;                // left the group to charge; rejoins once charged
  // The outputs the group has had, by id, as profile members: what auto-join joins them with.
  std::map<std::string, Json> remembered;
  bool remembered_dirty = false;  // differs from what the member store holds
  TimePoint remembered_saved{};   // when it was last written; writes are at most one a second
  HealthTracker health;
  std::optional<SleepTimer> sleep;
  std::optional<SceneTransition> transition;
  std::string scene;                       // the scene applied last; empty when none
  std::map<std::string, int> scene_times;  // scene name -> minute of the day it is applied at
  int last_minute = -1;                    // local minute of the day at the last tick; -1 before the first
  // Another zone that plays this output, if any: an output belongs to one zone at a time.
  std::function<std::optional<std::string>(const DeviceId&)> held_elsewhere;
  std::optional<Duration> lipsync;    // what the latency reporters were last told
  Duration lipsync_trim{0};           // [engine] lipsync_trim_ms: added to it, from a lip-sync check (P24)
  std::optional<Json> room_proposal;  // the last room measurement's proposal (room.cpp)
  // What room.apply replaced, by output: its equaliser and gain. Empty when nothing is applied.
  std::map<std::string, std::pair<dsp::EqSettings, float>> room_undo;
  std::string source_kind;                   // what source.select last chose; empty until then
  WatchState watch;                          // a video being watched (watch_session.cpp)
  std::string start_source = "loopback";     // [group] start_source: what the main zone plays at start
  std::string display_name = "Main zone";    // the zone as people see it (the desktop's name for its sink)
  std::map<std::string, std::string> names;  // [names]: outputs the owner renamed (device.rename)
  // The name to show for an output: the owner's, else what its backend calls it.
  [[nodiscard]] std::string name_of(const DeviceId& id, const std::string& own) const;
  Json published_state = Json::object();  // what clients were last told (state.get, "state" events)
  std::uint64_t revision = 0;             // goes up with every "state" event

  // Pushes latency + trim for one output into the engine (the single place this sum is formed).
  Status apply_latency(const DeviceId& id);
  // Takes the estimator's best value as the base latency and applies it.
  Status adopt_estimate(const DeviceId& id);
  // An output's status plus its latency source and confidence.
  [[nodiscard]] Json describe(const engine::OutputStatus& o) const;
  // The group's kind and its sync level: {"kind", "auto_calibrate", "sync": {...}}.
  [[nodiscard]] Json group_summary() const;
  // The state's group.joining: [{id, name}] of the outputs on their way in.
  [[nodiscard]] Json joining_json() const;
  // Takes [group] settings in the config's JSON shape; unknown or invalid values are ignored here because
  // the config service has already validated them.
  void adopt_group_config(const Json& group);
  // Starts a calibration of the whole group after `added` joined it, when that is wanted and possible.
  // Returns what was done, for the reply: {"job": N} or {"skipped": "<why>"}.
  Json calibrate_after_add(const DeviceId& added, bool explicit_latency);
  // Takes over what the member store holds. Called once, before the first client.
  void load_remembered();
  // Brings `remembered` up to date with the group's members and saves it when it changed (hotplug.cpp).
  void remember_members(bool flush = false);
  // Everything a frontend can change or needs to draw its controls, without the fast-moving numbers
  // (those are telemetry). No member is ever null, so a merge patch can describe any change.
  [[nodiscard]] Json build_state() const;
  // Compares the state with what was last published; a difference goes out as one "state" event.
  void publish_state();
};

Json ownership_json(const ServerContext& ctx);
// Read-modify-write of one output's parameters on the control thread; the reply describes the output.
Result<Json> update_params(ServerContext& ctx, const DeviceId& id,
                           const std::function<void(dsp::ChainParams&)>& f);
// The members of one equaliser band, for output.set_eq and for stored profiles.
std::vector<ParamSpec> eq_band_fields();

Json to_json(const engine::OutputStatus& o);
Json to_json(const engine::EngineStatus& s);
Json eq_to_json(const dsp::EqSettings& eq);
// "stereo", "left", "right" or "mono" when the matrix is that preset, otherwise "custom".
std::string route_name(const dsp::MixSettings& mix);
// {"ll", "lr", "rl", "rr"}: first letter the output's channel, second the source's.
Json matrix_to_json(const dsp::MixSettings& mix);
std::vector<ParamSpec> matrix_fields();
// Adds what the mixer sets (route, matrix, balance, inverted) to an output's JSON.
void add_mix(Json& j, const dsp::MixSettings& mix);
Result<dsp::EqSettings> eq_from_json(const Json& bands);
// {"high_pass_hz", "low_pass_hz", "slope_db"}, for output.set_crossover and for stored profiles.
std::vector<ParamSpec> crossover_fields();
Json crossover_to_json(const dsp::CrossoverSettings& c);
// `base` with the members that `a` has replaced. Not yet range-checked beyond the schema.
dsp::CrossoverSettings crossover_from(const Args& a, dsp::CrossoverSettings base);
// The name of the shipped preset these bands are, otherwise "custom".
std::string eq_preset_name(const dsp::EqSettings& eq);
// {"bands", "bypass", "preset"}
Json group_eq_to_json(const engine::GroupEq& eq);
// Adds what shapes the frequencies (crossover, role, eq_bypass, eq_preset) to an output's JSON.
void add_frequency(Json& j, const dsp::ChainParams& p);
// The layout the outputs' roles amount to, otherwise "custom".
std::string layout_name(const std::vector<engine::OutputStatus>& outputs);

// Creates the device from whichever provider has it and adds it to the engine with latency + trim, and
// with `params` when it has settings to start with. All of it on the calling (control) thread.
Status add_to_group(ServerContext& ctx, const DeviceId& id, std::optional<Duration> latency,
                    const dsp::ChainParams* params = nullptr);
// The same without holding up the control thread: finding the device and opening it run on ctx.opener,
// everything that touches the group on the control thread, and `done` is called there once with the
// outcome. Meanwhile the output is listed as joining. Without an opener it is add_to_group, at once.
void add_to_group_async(ServerContext& ctx, const DeviceId& id, std::optional<Duration> latency,
                        std::optional<dsp::ChainParams> params, std::function<void(Status)> done);

// One member of the group as profiles and the member store keep it.
struct MemberSettings {
  DeviceId id;
  std::string name;
  dsp::ChainParams params;
  Duration trim{0};
};
Json member_to_json(const ServerContext& ctx, const engine::OutputStatus& o);
// The four matrix cells of `matrix_fields()`.
dsp::MixSettings mix_from(const Args& a);
Result<MemberSettings> member_from_json(const Json& member);

// Lip-sync (lipsync.cpp). How long after a player hands audio to HuygenSync it is heard: the group
// latency plus how far ahead of the schedule ingest writes.
Duration lipsync_latency(const engine::EngineStatus& status, const engine::EngineConfig& config);
// Tells the reporters when it changed by a millisecond or more.
void tick_lipsync(ServerContext& ctx);

// Room correction (room.cpp): a proposal from a room measurement report.
Json room_proposal_from(const Json& report, const dsp::CorrectionConfig& config);

// Dynamics (handlers_dynamics.cpp).
Json compressor_to_json(const dsp::CompressorSettings& c);
// `j` holds any of the compressor's members; the others are taken from `base`.
Result<dsp::CompressorSettings> compressor_from_json(const Json& j, dsp::CompressorSettings base);
Json loudness_to_json(const dsp::LoudnessSettings& l);
Result<dsp::LoudnessSettings> loudness_from_json(const Json& j, dsp::LoudnessSettings base);
// A gain `t` (0..1) of the way from `from` to `to`: even steps in decibels, linear near silence.
float blend_gain(float from, float to, double t);
void stop_source(ServerContext& ctx);
void tick_sleep(ServerContext& ctx, TimePoint now);
// Battery: warns as speakers run down, fades one out of the group before it cuts out, and lets it back in
// when it is charged.
void tick_battery(ServerContext& ctx, TimePoint now);
// Self-healing sync (P23, heal.cpp): triggers and the tick that starts quiet checks and applies them.
void heal_trigger(ServerContext& ctx, const DeviceId& id, HealTrigger why);
void tick_self_heal(ServerContext& ctx, TimePoint now);
// Codec policy "auto": watches the Bluetooth speakers' health and membership and switches codecs.
void tick_codecs(ServerContext& ctx, TimePoint now);
// Asks the backend to switch one speaker's codec; what follows (reopen, delay, measurement, the
// codec_changed event) happens on the control thread when the backend is done.
Result<std::uint64_t> start_codec_switch(ServerContext& ctx, const DeviceId& id,
                                         const device::BluetoothDevice& d, device::Codec codec);
// A Bluetooth job's event payload.
Json bluetooth_job_json(const device::BluetoothEvent& e);
// Scenes (scenes.cpp): crossfades in progress and the schedule, once per API tick.
void tick_scenes(ServerContext& ctx, TimePoint now);
void load_scene_times(ServerContext& ctx);

// Hot-plug (hotplug.cpp). A provider reported a device: announces it, reopens it if it is a member that
// was lost, and lets it join if the group had it before.
void on_device_change(ServerContext& ctx, device::DeviceChange change, const device::DeviceInfo& info);
// Adds `id` with its remembered settings if the group had it before, automatic joining is on and it is
// not a member. Returns whether it joined. At once (at start, before the first client).
bool join_known(ServerContext& ctx, const DeviceId& id);
// The same off the control thread (hot-plug): `joined` runs on the control thread if it did.
void join_known_async(ServerContext& ctx, const DeviceId& id, std::function<void()> joined);
// Lets every known output that is present join: at start, at once (`now`: before the first client sees
// the state), and off the control thread when automatic joining is switched on.
void join_all_known(ServerContext& ctx, bool now = true);
// Replaces what the zone plays (source.select, and [group] start_source when the daemon starts).
Result<Json> select_source(ServerContext& ctx, const std::string& kind, const Json& params);
// The group no longer wants `id` back by itself.
void forget_member(ServerContext& ctx, const DeviceId& id);
// The id of a Bluetooth output is its address, alone or after a backend's prefix; nullopt for others.
[[nodiscard]] std::optional<int> battery_of(const ServerContext& ctx, const DeviceId& id);
// The Bluetooth device behind an output id ("bluealsa:AA:..", or the bare address), when there is one.
[[nodiscard]] std::optional<device::BluetoothDevice> bluetooth_of(const ServerContext& ctx,
                                                                  const DeviceId& id);
// The codec an output plays, as the latency database keys it ("sbc", or BlueALSA's name in lower case for
// one we have no name for); empty for a wired output or when unknown.
[[nodiscard]] std::string codec_of(const ServerContext& ctx, const DeviceId& id);
// Gives the estimator what the latency database stores for this output and its current codec.
void seed_from_database(ServerContext& ctx, const DeviceId& id);

void apply_calibration(ServerContext& ctx, const Json& report);
// Queues a calibration of `ids` (empty: the whole group); its result is applied on the control thread.
// `mic`: "" this computer's microphone, "phone" the listening phone's (P22).
JobId submit_calibration(ServerContext& ctx, std::vector<DeviceId> ids, std::string mic = {});

void register_engine_commands(CommandExecutor& ex, ServerContext& ctx);
void register_source_commands(CommandExecutor& ex, ServerContext& ctx);
void register_file_commands(CommandExecutor& ex, ServerContext& ctx);
void register_config_commands(CommandExecutor& ex, ServerContext& ctx);
void register_device_commands(CommandExecutor& ex, ServerContext& ctx);
void register_group_commands(CommandExecutor& ex, ServerContext& ctx);
void register_output_commands(CommandExecutor& ex, ServerContext& ctx);
void register_frequency_commands(CommandExecutor& ex, ServerContext& ctx);
void register_calibration_commands(CommandExecutor& ex, ServerContext& ctx);
void register_telemetry_commands(CommandExecutor& ex, ServerContext& ctx);
void register_dynamics_commands(CommandExecutor& ex, ServerContext& ctx);
void register_hearing_commands(CommandExecutor& ex, ServerContext& ctx);
void register_shortcut_commands(CommandExecutor& ex, ServerContext& ctx);
void register_scene_commands(CommandExecutor& ex, ServerContext& ctx);
void register_room_commands(CommandExecutor& ex, ServerContext& ctx);
void register_lipsync_commands(CommandExecutor& ex, ServerContext& ctx);
void register_ownership_commands(CommandExecutor& ex, ServerContext& ctx);
// api.schema and state.get; registered last, so the schema lists every method.
void register_api_commands(CommandExecutor& ex, ServerContext& ctx);

}  // namespace huysync::api::detail
