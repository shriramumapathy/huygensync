// Services: what the composition root (the daemon) plugs into the API server. Every member is optional;
// a command whose service is absent fails with kUnavailable instead of pretending to work.
// Thread-safety: each service documents its own; the API calls them from the control thread or a job.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/api/entitlements.hpp"
#include "huysync/api/job_manager.hpp"
#include "huysync/api/media.hpp"
#include "huysync/api/protocol.hpp"
#include "huysync/api/receivers.hpp"
#include "huysync/api/watch.hpp"
#include "huysync/device/bluetooth_manager.hpp"
#include "huysync/device/device_ownership.hpp"
#include "huysync/device/output_device.hpp"
#include "huysync/source/audio_source.hpp"
#include "huysync/source/desktop_volume.hpp"
#include "huysync/source/latency_reporter.hpp"
#include "huysync/util/wall_clock.hpp"

namespace huysync::api {

struct SourceKind {
  std::string name;
  std::string description;
};

class SourceFactory {
 public:
  virtual ~SourceFactory() = default;
  [[nodiscard]] virtual std::vector<SourceKind> kinds() const = 0;
  // `params` were checked to be an object; the factory validates their contents.
  virtual Result<std::unique_ptr<source::AudioSource>> create(std::string_view kind, const Json& params) = 0;
  // A source of kind "mix" plays several at once. Changes one of the latest mix's gains while it plays.
  virtual Status set_mix_gain(std::size_t index, float gain) {
    (void)index;
    (void)gain;
    return Error{ErrorCode::kUnsupported, "no source can be mixed here"};
  }
  // The latest mix: [{"kind", "gain"}] in its order, and how far it is ducked now; empty when none.
  [[nodiscard]] virtual Json mix_state() const { return Json::array(); }
};

// Named group profiles, stored as JSON documents with this shape:
//   {"name": "...", "members": [{"id": "...", "gain": 1.0, "route": "stereo", "muted": false,
//                                "trim_ms": 0.0, "eq": [...]}], "volume": 1.0, "latency_mode": "balanced"}
class ProfileStore {
 public:
  virtual ~ProfileStore() = default;
  virtual Status save(const std::string& name, const Json& profile) = 0;
  virtual Result<Json> load(const std::string& name) = 0;
  virtual std::vector<std::string> list() = 0;
};

// The outputs the group has had, each with the settings it had: what an output that appears again joins
// with. One JSON array of profile members ({"id", "name", "gain", "muted", "trim_ms", "eq", ...}).
class MemberStore {
 public:
  virtual ~MemberStore() = default;
  // An empty array when nothing was saved yet.
  virtual Result<Json> load() = 0;
  virtual Status save(const Json& members) = 0;
};

// The zones besides "main", by name, so they are there again after a restart.
class ZoneStore {
 public:
  virtual ~ZoneStore() = default;
  virtual std::vector<std::string> load() = 0;
  virtual Status save(const std::vector<std::string>& names) = 0;
};

// Absolute downstream latencies per device, persisted across runs (the device database).
struct StoredLatency {
  Duration value{0};
  Duration stddev{0};
  std::string source;  // acoustic | manual | delay_report | database | imported
};

// `codec` is what a Bluetooth device plays ("sbc", "aac", ...), empty for a wired output or when unknown:
// a codec changes the delay by tens of milliseconds, so each codec keeps its own figure. A lookup for a codec
// prefers that codec's record and falls back to one stored without a codec; one without a codec takes any.
class LatencyDatabase {
 public:
  virtual ~LatencyDatabase() = default;
  virtual std::optional<StoredLatency> lookup(const DeviceId& id, std::string_view codec) = 0;
  virtual void record(const DeviceId& id, std::string_view codec, Duration latency, Duration stddev,
                      std::string_view source) = 0;
};

// Acoustic calibration (Phase 7). Runs inside a job. `mic` names the microphone: "" this computer's,
// "phone" the paired phone that is listening (P22); the report says which ("mic").
class CalibrationService {
 public:
  virtual ~CalibrationService() = default;
  // Measures the listed devices (all group members if empty) and returns a report.
  virtual Result<Json> calibrate(JobContext& job, const std::vector<DeviceId>& devices,
                                 std::string_view mic) = 0;
  virtual Result<Json> verify(JobContext& job, const DeviceId& device) = 0;
  // A quiet check of one device while the music plays (P23, engine::quiet_plan); changes nothing.
  virtual Result<Json> check(JobContext& job, const DeviceId& device) {
    (void)job;
    (void)device;
    return Error{ErrorCode::kUnsupported, "this calibration service cannot check quietly"};
  }
  [[nodiscard]] virtual Result<Json> last_report() const = 0;
  // The last report as the API finished it (a phone's figures anchored, P22), for last_report().
  virtual void replace_last_report(const Json& report) { (void)report; }
  // Measures each device's frequency response and level at the microphone, with a wide sweep (room
  // correction). The report's devices carry "response": {"hz": [...], "db": [...]} and "level_db".
  virtual Result<Json> measure_room(JobContext& job, const std::vector<DeviceId>& devices,
                                    std::string_view mic) {
    (void)job;
    (void)devices;
    (void)mic;
    return Error{ErrorCode::kUnsupported, "this calibration service cannot measure the room"};
  }
};

// The desktop's own file chooser (the file manager's dialog), opened on the computer HuygenSync runs on,
// so a file to play is picked by pointing at it, not by typing its path. `done` is called exactly once,
// from any thread: with the chosen file's path, kCancelled when the person closed the dialog, or another
// error when there is no file chooser (no desktop session, no portal). Not real-time safe.
class FilePicker {
 public:
  virtual ~FilePicker() = default;
  enum class Kind { kAudio, kVideo };  // which files the chooser offers first
  virtual void pick(const std::string& title, Kind kind, std::function<void(Result<std::string>)> done) = 0;
};

// Persistent daemon settings (config.get / config.set). Values use the config file's sections:
//   {"engine":{"latency_mode":"balanced","resampler_quality":"balanced"},"api":{...},"controller":{...},
//    "group":{"kind":"speakers","auto_calibrate":true,"auto_join":true}}
class ConfigService {
 public:
  virtual ~ConfigService() = default;
  virtual Json get() = 0;
  // Merges `patch` (same shape, any subset), validates and saves. Nothing changes on error.
  virtual Result<Json> set(const Json& patch) = 0;
};

struct Services {
  std::vector<device::DeviceProvider*> providers;
  device::BluetoothManager* bluetooth = nullptr;
  device::DeviceOwnership* ownership = nullptr;  // absent: outputs are not taken from the desktop
  SourceFactory* sources = nullptr;
  FilePicker* file_picker = nullptr;    // absent: files are named by their path
  MediaReader* media = nullptr;         // absent: no Watch (the daemon was built without FFmpeg)
  MediaServer* media_server = nullptr;  // absent: no file to show a picture from (Watch plays sound only)
  std::vector<TvFinder*> tv_finders;    // TVs on the network (DLNA, Google Cast); empty: screens only
  // Watch's remembered picture delays, one document "picture-delays": {target id: ms}. Absent: per run.
  ProfileStore* watch_store = nullptr;
  ProfileStore* profiles = nullptr;
  // Told how late sound comes out of the group (lip-sync): the HuygenSync sink, the add-ons' file.
  std::vector<source::LatencyReporter*> latency_reporters;
  // The desktop's volume for the HuygenSync sink, kept equal to the group volume (the volume keys).
  // Absent: no sink, or not the main zone.
  source::DesktopVolume* desktop_volume = nullptr;
  ZoneStore* zones = nullptr;      // absent: zones last until the daemon stops
  ProfileStore* scenes = nullptr;  // scenes: the same documents as profiles, plus dynamics and a time
  // Hearing profiles by name: {"points": [{hz, level_db}], "bands": [...]}. Absent: none can be saved.
  ProfileStore* hearing = nullptr;
  // Local time of day, for scenes applied at a time. Absent: scenes cannot be scheduled.
  const util::WallClock* wall = nullptr;
  MemberStore* members = nullptr;  // absent: known outputs are remembered until the daemon stops
  LatencyDatabase* latencies = nullptr;
  CalibrationService* calibration = nullptr;
  ReceiverMonitor* receivers = nullptr;  // AirPlay and Spotify receivers (P25); absent: not looked for
  ConfigService* config = nullptr;
  const Entitlements* entitlements = nullptr;  // absent: every feature is allowed
  std::function<void()> on_shutdown;
  // The web UI's address on this computer, with its session token; absent or empty when it is off.
  // Only clients on this computer may ask (a paired phone may not: api::restricted_method).
  std::function<std::string()> web_url;
  // Home Assistant through MQTT (P27): {enabled, connected, broker, error}; absent: this build has none.
  std::function<Json()> mqtt_status;
};

}  // namespace huysync::api
