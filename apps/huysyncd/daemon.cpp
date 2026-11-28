#include "daemon.hpp"

#include <array>
#include <cctype>
#include <fstream>
#include <random>

#include "huysync/api/acoustic_calibrator.hpp"
#include "huysync/api/api_server.hpp"
#include "huysync/api/in_process_transport.hpp"
#include "huysync/config/config_service.hpp"
#include "huysync/config/device_database.hpp"
#include "huysync/config/lipsync_file.hpp"
#include "huysync/config/paths.hpp"
#include "huysync/config/profile_store.hpp"
#include "huysync/config/remote_store.hpp"
#include "huysync/config/zone_store.hpp"
#include "huysync/source/latency_reporter.hpp"
#include "huysync/util/system_clock.hpp"
#include "huysync/util/version.hpp"

#include "default_source_factory.hpp"
#include "fake/fake_mic.hpp"
#include "fake/fake_provider.hpp"
#include "ownership.hpp"
#include "platform.hpp"
#include "realtime.hpp"
#if defined(HUYSYNC_HAVE_ALSA_BACKEND)
#include "alsa/alsa_output.hpp"
#endif
#if defined(HUYSYNC_HAVE_BLUEALSA_BACKEND)
#include "bluealsa/bluealsa.hpp"
#endif
#if defined(HUYSYNC_HAVE_PIPEWIRE_BACKEND)
#include "pipewire/pipewire_backend.hpp"
#endif
#if defined(HUYSYNC_HAVE_WASAPI_BACKEND)
#include "wasapi/wasapi_backend.hpp"
#include "winrt_bt/winrt_bluetooth.hpp"
#endif
#if defined(HUYSYNC_HAVE_BLUEZ_BACKEND)
#include "bluez/bluez_manager.hpp"
#include "mpris/receiver_monitor.hpp"
#endif
#include "fake/fake_file_picker.hpp"
#if defined(HUYSYNC_HAVE_UPNP)
#include "upnp/dlna.hpp"
#endif
#if defined(HUYSYNC_HAVE_CAST)
#include "cast/cast.hpp"
#endif
#include "fake/fake_receivers.hpp"
#if defined(HUYSYNC_HAVE_PORTAL)
#include "file_chooser.hpp"
#endif
#if defined(HUYSYNC_HAVE_MQTT)
#include "mqtt/mqtt_bridge.hpp"
#endif
#if defined(HUYSYNC_HAVE_FFMPEG_SOURCE)
#include "ffmpeg_source.hpp"
#endif
#if defined(HUYSYNC_HAVE_WEBUI)
#include "http/http_transport.hpp"
#include "http/media_server.hpp"
#include "webaudio/phone_mic.hpp"
#include "webaudio/webaudio.hpp"
#endif
#if defined(HUYSYNC_HAVE_TLS)
#include "tls/tls.hpp"
#endif

namespace huysync::daemon {

struct Daemon::Parts {
  Logger* log = nullptr;
  util::SystemClock clock;
  util::SystemWallClock wall;
  std::unique_ptr<config::FileSystem> fs;
  // Held from before the takeover until after the release: two daemons must never work on one takeover
  // record (a start during another daemon's shutdown did, on real hardware).
  std::unique_ptr<platform::InstanceGuard> instance;
  std::unique_ptr<config::FileStore> config_store;
  std::unique_ptr<config::FileStore> state_store;
  std::unique_ptr<config::FileConfigService> config;
  std::unique_ptr<config::TomlProfileStore> profiles;
  std::unique_ptr<config::TomlProfileStore> scenes;
  std::unique_ptr<config::TomlProfileStore> hearing;
  std::unique_ptr<config::TomlProfileStore> watch_store;  // Watch's picture delays
  // Watch: declared before the API server, so they outlive it.
  std::unique_ptr<api::MediaReader> media;
  std::unique_ptr<api::MediaServer> media_server;
  std::vector<std::unique_ptr<api::TvFinder>> tv_finders;
  std::unique_ptr<config::TomlZoneStore> zones;
  std::unique_ptr<config::TomlRemoteStore> remotes;
  std::unique_ptr<api::RemoteAccess> remote;         // the phone remote, when it is on
  std::unique_ptr<config::TomlMemberStore> members;  // outlives the server, which saves into it on stop
  std::unique_ptr<config::DeviceDatabase> devices_db;
  // The lip-sync figure for the player add-ons; removed when the daemon stops (the file object's
  // destructor), after the server, which reports into it, is gone.
  std::unique_ptr<config::FileStore> runtime_store;
  std::unique_ptr<config::LipsyncFile> lipsync;
  std::unique_ptr<engine::Engine> engine;
  // BlueALSA's pcm-io threads raised to real time as they appear (with --realtime).
  std::unique_ptr<HelperThreadPromoter> rt_helpers;
#if defined(HUYSYNC_HAVE_WASAPI_BACKEND)
  std::unique_ptr<source::LoopbackProvider> wasapi_loopback;  // Windows: the computer's sound
  std::unique_ptr<source::LatencyReporter> vad_latency;  // Windows: the delay told to HuygenSync's driver
#endif
#if defined(HUYSYNC_HAVE_PIPEWIRE_BACKEND)
  std::shared_ptr<backends::pipewire::Session> pipewire;
  std::unique_ptr<source::LoopbackProvider> loopback;
#endif
  // Before the providers and the ownership, which both refer to it.
  std::unique_ptr<device::BluetoothManager> bluetooth;
  OwnershipParts ownership;
  std::vector<std::unique_ptr<device::DeviceProvider>> providers;
  backends::fake::FakeProvider* fake_provider = nullptr;
  std::unique_ptr<sources::DefaultSourceFactory> sources;
  std::unique_ptr<api::AcousticCalibrator> calibrator;
  std::unique_ptr<api::ReceiverMonitor> receivers;  // AirPlay and Spotify (P25): looked at, never started
  std::unique_ptr<api::Transport> socket;  // huysyncctl and the tray: a Unix socket, or Windows' named pipe
#if defined(HUYSYNC_HAVE_WEBUI)
  std::unique_ptr<webui::HttpTransport> http;
#if defined(HUYSYNC_HAVE_MQTT)
  std::unique_ptr<backends::mqtt::MqttBridge> mqtt;  // Home Assistant (P27), when on
  std::string mqtt_problem;
#endif
  std::string authority_sha256;  // the phone remote's HTTPS authority; empty: plain HTTP
  backends::webaudio::GuestSpeakers* guests = nullptr;  // owned by providers
  std::unique_ptr<backends::webaudio::PhoneMics> phone_mics;
#endif
  api::InProcessTransport internal;  // the daemon's own client: it logs every event
  std::shared_ptr<api::InProcessTransport::Client> event_log;
  std::unique_ptr<api::ApiServer> server;
  // After the server, so it is destroyed first: a dialog still open is dropped while the zone that would
  // be answered is still there.
  std::unique_ptr<api::FilePicker> file_picker;
  std::unique_ptr<platform::StopRequests> stop;
  std::string backend;
  std::filesystem::path socket_path;
};

namespace {

using Fields = Logger::Fields;

std::unique_ptr<backends::fake::FakeProvider> make_fake_provider(util::Clock& clock, int n) {
  auto p = std::make_unique<backends::fake::FakeProvider>(clock);
  for (int i = 0; i < n; ++i) {
    backends::fake::FakeOutputConfig c;
    c.info.id = DeviceId{"fake-" + std::to_string(i)};
    c.info.name = "Simulated speaker " + std::to_string(i + 1);
    c.info.kind = i % 2 == 0 ? device::DeviceKind::kBluetooth : device::DeviceKind::kVirtual;
    if (i % 2 == 0) c.info.reported_latency = std::chrono::milliseconds(150);
    c.native_rate = i % 3 == 1 ? 44100.0 : 48000.0;
    c.ppm = (i % 3 - 1) * 40.0;
    c.downstream_latency = std::chrono::milliseconds(60 + 35 * i);
    c.wake_jitter = std::chrono::milliseconds(1);
    c.seed = static_cast<std::uint32_t>(i + 1);
    c.shared_log = true;  // the fake room's microphone reads it from the calibration job's thread
    p->add(c);
  }
  return p;
}

// The web UI files: next to an installed binary (<prefix>/share/huysync/webui), else the build default.
std::filesystem::path default_webui_dir() {
  std::error_code ec;
  const auto exe = platform::executable_path();
  if (!exe.empty()) {
    const auto installed = exe.parent_path().parent_path() / "share" / "huysync" / "webui";
    if (std::filesystem::exists(installed / "index.html", ec)) return installed;
    const auto beside = exe.parent_path() / "webui";  // Windows: the installer puts it next to the program
    if (std::filesystem::exists(beside / "index.html", ec)) return beside;
  }
  return {};  // HttpTransport falls back to the directory configured at build time
}

}  // namespace

#if defined(HUYSYNC_HAVE_WEBUI) && defined(HUYSYNC_HAVE_TLS)
// HTTPS for the phone remote: this computer's own authority (made once) and a certificate for its LAN
// addresses and name. When it cannot be set up, the remote stays plain HTTP and the log says why.
// Returns the authority's fingerprint, or nothing when it stays plain HTTP.
std::string set_up_remote_tls(webui::HttpConfig& hc, const std::filesystem::path& dir, std::int64_t now,
                              Logger& log) {
  std::string computer = platform::computer_name();
  std::erase_if(computer,
                [](char c) { return !(std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-'); });
  if (computer.empty()) computer = "huysync";
  const std::vector<std::string> ips = webui::private_addresses();
  const std::vector<std::string> names{computer + ".local"};
  backends::tls::LocalAuthority authority(dir);
  auto b = authority.ensure(ips, names, computer, now);
  if (!b) {
    log.log(Level::kWarn, "phone remote stays on plain HTTP", {{"error", b.error().describe()}});
    return {};
  }
  auto server = backends::tls::TlsServer::create(b->server, b->authority.cert_pem);
  if (!server) {
    log.log(Level::kWarn, "phone remote stays on plain HTTP", {{"error", server.error().describe()}});
    return {};
  }
  hc.remote_tls = *server;
  hc.authority_pem = b->authority.cert_pem;
  hc.authority_profile = backends::tls::mobileconfig(b->authority.cert_pem, computer);
  hc.authority_sha256 = b->authority_info.sha256;
  return b->authority_info.sha256;
}
#endif

Result<std::unique_ptr<Daemon>> Daemon::create(const Options& o, Logger& log) {
  std::unique_ptr<Daemon> d(new Daemon());
  d->p_ = std::make_unique<Parts>();
  Parts& p = *d->p_;
  p.log = &log;

  // --- stop requests: signals (blocked by main() before any thread existed) or Ctrl+C, and the API -------
  platform::block_signals();
  p.stop = platform::StopRequests::make();

  // --- paths and stores --------------------------------------------------------------------------------
  const Directories dirs = resolve_directories(o);
  const auto& config_dir = dirs.config;
  const auto& state_dir = dirs.state;
  if (config_dir.empty() || state_dir.empty())
    return Error{ErrorCode::kUnavailable, "cannot work out config/state directories"};
  p.fs = platform::make_filesystem();
  (void)p.fs->create_directories(config_dir);
  (void)p.fs->create_directories(state_dir);
  auto instance = platform::lock_instance(state_dir);
  if (!instance) return instance.error();
  p.instance = std::move(instance).value();
  p.config_store = std::make_unique<config::FileStore>(*p.fs, config_dir);
  p.state_store = std::make_unique<config::FileStore>(*p.fs, state_dir);
  p.config = std::make_unique<config::FileConfigService>(*p.config_store);
  if (auto s = p.config->load(); !s)
    log.log(Level::kWarn, "config ignored, using defaults", {{"error", s.error().describe()}});
  p.profiles = std::make_unique<config::TomlProfileStore>(*p.state_store);
  p.scenes = std::make_unique<config::TomlProfileStore>(*p.state_store, "scenes");
  p.hearing = std::make_unique<config::TomlProfileStore>(*p.state_store, "hearing");
  p.watch_store = std::make_unique<config::TomlProfileStore>(*p.state_store, "watch");
  p.members = std::make_unique<config::TomlMemberStore>(*p.state_store);
  p.zones = std::make_unique<config::TomlZoneStore>(*p.state_store);
  p.remotes = std::make_unique<config::TomlRemoteStore>(*p.state_store);
  p.devices_db = std::make_unique<config::DeviceDatabase>(*p.state_store, p.wall);
  if (auto s = p.devices_db->load(); !s) {
    log.log(Level::kWarn, "device database is corrupt; moved aside and starting empty",
            {{"error", s.error().describe()}});
    (void)p.devices_db->quarantine_and_reset();
  }
  const config::Config cfg = p.config->current();

  // --- engine --------------------------------------------------------------------------------------------
  engine::EngineConfig ec;
  ec.latency_mode = cfg.latency_mode;
  if (cfg.latency_ms) ec.custom_latency = from_ms(*cfg.latency_ms);
  ec.quality = cfg.resampler_quality;
  ec.fade_in =
      std::chrono::milliseconds(300);  // an output that joins or comes back does not start with a bang
  ec.controller.kp = cfg.controller_kp;
  ec.controller.ki = cfg.controller_ki;
  if (o.realtime) {
    Logger* l = &log;
    ec.on_thread_start = [l](engine::ThreadRole role) {
      const auto outcome = request_realtime(role);
      l->log(Level::kDebug, "thread started",
             {{"role", std::to_string(static_cast<int>(role))}, {"priority", outcome}});
    };
  }
  p.engine = std::make_unique<engine::Engine>(ec, p.clock);
  if (o.realtime) {
    Logger* l = &log;
    p.rt_helpers = std::make_unique<HelperThreadPromoter>(
        p.clock, [l](const std::string& name, std::uint64_t tid, const std::string& outcome) {
          l->log(outcome.starts_with("granted") ? Level::kInfo : Level::kWarn, "audio helper thread",
                 {{"name", name}, {"tid", std::to_string(tid)}, {"priority", outcome}});
        });
  }

  // --- backends -------------------------------------------------------------------------------------------
  std::string backend = o.backend;
#if defined(HUYSYNC_HAVE_ALSA_BACKEND)
  if (backend == "auto") backend = "owned";
#endif
#if defined(HUYSYNC_HAVE_WASAPI_BACKEND)
  if (backend == "auto") backend = "wasapi";
#endif
  if (backend == "auto") backend = "fake";
  p.backend = backend;
  if (backend == "fake") {
    auto fake = make_fake_provider(p.clock, o.fake_devices);
    p.fake_provider = fake.get();
    p.providers.push_back(std::move(fake));
    auto bt = std::make_unique<backends::fake::FakeBluetooth>();
    bt->add_nearby(device::BluetoothDevice{DeviceId{"AA:BB:CC:00:00:01"}, "Simulated BT speaker", false,
                                           false, false, -48, std::chrono::milliseconds(150)});
    bt->set_immediate(true);
    p.bluetooth = std::move(bt);
    p.ownership = make_simulated_ownership();
    if (const auto r = device::jack_route_from_string(cfg.jack_route)) {
      (void)p.ownership.coordinator->set_jack_route(*r);
    }
    (void)p.ownership.coordinator->take_over();
  } else if (backend == "wasapi") {
#if defined(HUYSYNC_HAVE_WASAPI_BACKEND)
    // Windows (UNTESTED): WASAPI outputs, Windows' own Bluetooth, WASAPI loopback for the computer's sound.
    // The outputs stay shared with other programs until W4 (docs/WINDOWS_PLAN.md) takes them.
    auto redirect = std::make_shared<backends::wasapi::Redirect>();
    p.providers.push_back(backends::wasapi::make_provider(p.clock, redirect, o.wasapi_exclusive));
    if (auto bt = backends::winrt_bt::make_manager())
      p.bluetooth = std::move(bt).value();
    else
      log.log(Level::kWarn, "no Bluetooth", {{"error", bt.error().describe()}});
    // HuygenSync's own driver (W5) when installed: its output is the spare the takeover moves the desktop
    // to, read straight from the driver, and it tells players the speakers' delay. Else WASAPI loopback.
    if (backends::wasapi::vad_installed()) {
      p.wasapi_loopback = backends::wasapi::make_vad_loopback(p.clock);
      p.vad_latency = backends::wasapi::make_vad_latency();
    } else {
      p.wasapi_loopback = backends::wasapi::make_loopback(p.clock);
    }
    // The takeover (W4): the desktop's default output moves to a spare one, whose sound the loopback
    // captures and the group plays. Recorded first, so a killed daemon is put right at the next start.
    p.ownership.platform = backends::wasapi::make_takeover(redirect);
    p.ownership.coordinator =
        std::make_unique<ownership::OwnershipCoordinator>(*p.ownership.platform, *p.state_store);
    auto* own = p.ownership.coordinator.get();
    const auto taken = o.takeover ? own->take_over() : own->release();
    log_ownership(log, *own,
                  !o.takeover ? "left the desktop's audio alone"
                  : taken     ? "routed the desktop's sound through HuygenSync"
                              : "could not route the desktop's sound through HuygenSync");
#else
    return Error{ErrorCode::kUnsupported, "this build has no WASAPI backend"};
#endif
  } else if (auto s = d->start_owned(o); !s) {
    return s.error();
  }

  // --- sources -------------------------------------------------------------------------------------------
  sources::Decoder decoder;
#if defined(HUYSYNC_HAVE_FFMPEG_SOURCE)
  decoder = [](const std::string& path) { return sources::open_ffmpeg_source(path); };
  p.media = sources::make_media_reader();
#endif
#if defined(HUYSYNC_HAVE_WEBUI)
  if (auto m = webui::make_media_server())
    p.media_server = std::move(m).value();
  else
    log.log(Level::kWarn, "Watch: no media server", {{"error", m.error().describe()}});
#endif
  sources::CaptureFactory capture;
#if defined(HUYSYNC_HAVE_ALSA_BACKEND)
  // With the cards taken from the desktop, "default" (the sound server) has no microphone left: open the
  // card's own capture device instead.
  capture = [&clock = p.clock, requested = o.capture_device,
             owned = p.fake_provider == nullptr &&
                     o.takeover]() -> Result<std::unique_ptr<device::CaptureDevice>> {
    std::string device = requested;
    if (owned && device == "default") device = backends::alsa::first_capture_pcm().value_or(device);
    device::DeviceInfo info;
    info.id = DeviceId{"alsa:" + device};
    info.name = device + " capture";
    return backends::alsa::make_capture(info, device, clock);
  };
#endif
#if defined(HUYSYNC_HAVE_WASAPI_BACKEND)
  if (backend == "wasapi")
    capture = [&clock = p.clock] { return backends::wasapi::open_default_capture(clock); };
#endif
  source::LoopbackProvider* loopback = nullptr;
#if defined(HUYSYNC_HAVE_PIPEWIRE_BACKEND)
  loopback = p.loopback.get();
#endif
#if defined(HUYSYNC_HAVE_WASAPI_BACKEND)
  if (p.wasapi_loopback) loopback = p.wasapi_loopback.get();
#endif
  p.sources = std::make_unique<sources::DefaultSourceFactory>(decoder, capture, loopback);

  // --- calibration: the fake room for the fake backend, otherwise the default capture device -----------
  api::AcousticCalibrator::MicFactory mic;
  if (p.fake_provider != nullptr) {
    mic = [&p](std::string_view) -> Result<std::unique_ptr<device::CaptureDevice>> {
      backends::fake::FakeMicConfig mc;
      mc.wait_for_outputs = true;  // the outputs play on their own threads, which may run late under load
      for (const auto& o2 : p.engine->outputs()) {
        if (auto f = p.fake_provider->holding(o2.id)) {
          backends::fake::RoomSource src;
          src.output = f.get();
          src.keep = std::move(f);
          src.distance_m = 2.0;
          src.paths.assign(
              1, backends::fake::RoomPath{std::chrono::milliseconds(0),
                                          0.5F});  // assign(): GCC 13 -Warray-bounds false positive on ={...}
          mc.sources.push_back(src);
        }
      }
      return std::unique_ptr<device::CaptureDevice>(std::make_unique<backends::fake::FakeMic>(mc, p.clock));
    };
  } else if (capture) {
    mic = [capture](std::string_view) { return capture(); };
  }
#if defined(HUYSYNC_HAVE_WEBUI)
  // A paired phone's microphone (P22) measures at the seat; it comes in over the phone remote's listener.
  if (o.remote || cfg.remote_enabled) {
    p.phone_mics = std::make_unique<backends::webaudio::PhoneMics>(p.clock);
    mic = [computer = std::move(mic), phones = p.phone_mics.get()](
              std::string_view which) -> Result<std::unique_ptr<device::CaptureDevice>> {
      if (which == "phone") return phones->open();
      if (!computer) return Error{ErrorCode::kUnavailable, "this computer has no microphone to measure with"};
      return computer(which);
    };
  }
#endif
  if (mic) p.calibrator = std::make_unique<api::AcousticCalibrator>(*p.engine, p.clock, mic);

  // --- API -------------------------------------------------------------------------------------------------
  p.socket_path = !o.socket.empty() ? std::filesystem::path(o.socket) : dirs.runtime / "huysync.sock";
  // Next to the socket: $XDG_RUNTIME_DIR/huysync by default, and inside a test's own directory when it
  // passes --socket, so a test daemon never touches the real one's file.
  const auto runtime_dir = p.socket_path.parent_path() / "huysync";
  (void)p.fs->create_directories(runtime_dir);
  p.runtime_store = std::make_unique<config::FileStore>(*p.fs, runtime_dir);
  p.lipsync = std::make_unique<config::LipsyncFile>(*p.runtime_store);
#if defined(HUYSYNC_HAVE_WEBUI)
  // Guest phones as speakers (P21) come in over the phone remote's listener.
  if (o.remote || cfg.remote_enabled) {
    auto guests = std::make_unique<backends::webaudio::GuestSpeakers>(p.clock);
    p.guests = guests.get();
    p.providers.push_back(std::move(guests));
  }
#endif
  api::Services services;
  for (auto& prov : p.providers) services.providers.push_back(prov.get());
  services.bluetooth = p.bluetooth.get();
  services.ownership = p.ownership.coordinator.get();
  services.sources = p.sources.get();
  // The file chooser: the desktop's own (portal) with real devices; a fake one that opens nothing for the
  // simulated daemon, which tests run on the owner's desktop.
  if (backend == "fake") {
    p.file_picker = std::make_unique<backends::fake::FakeFilePicker>(o.fake_pick);
  } else {
#if defined(HUYSYNC_HAVE_PORTAL)
    p.file_picker = backends::portal::make_file_chooser();
#endif
  }
  services.file_picker = p.file_picker.get();
  // TVs on the network: only with real devices (the simulated daemon, which tests run, stays off the
  // network).
#if defined(HUYSYNC_HAVE_UPNP)
  if (backend != "fake") p.tv_finders.push_back(backends::upnp::make_dlna_finder(p.clock));
#endif
#if defined(HUYSYNC_HAVE_CAST)
  if (backend != "fake") p.tv_finders.push_back(backends::cast::make_cast_finder(p.clock));
#endif
  services.media = p.media.get();
  services.media_server = p.media_server.get();
  services.watch_store = p.watch_store.get();
  for (auto& f : p.tv_finders) services.tv_finders.push_back(f.get());
  services.profiles = p.profiles.get();
  services.members = p.members.get();
  services.scenes = p.scenes.get();
  services.hearing = p.hearing.get();
  services.zones = p.zones.get();
  services.latency_reporters.push_back(p.lipsync.get());
#if defined(HUYSYNC_HAVE_WASAPI_BACKEND)
  if (p.vad_latency) services.latency_reporters.push_back(p.vad_latency.get());
#endif
#if defined(HUYSYNC_HAVE_PIPEWIRE_BACKEND)
  if (p.loopback) {
    services.latency_reporters.push_back(backends::pipewire::latency_reporter(*p.loopback));
    services.desktop_volume = backends::pipewire::desktop_volume(*p.loopback);
  }
#endif
  services.wall = &p.wall;
  services.latencies = p.devices_db.get();
  services.calibration = p.calibrator.get();
  // The simulated daemon shows made-up receivers and never reads the session bus.
  if (p.fake_provider != nullptr) {
    p.receivers = std::make_unique<backends::fake::FakeReceivers>();
  } else {
#if defined(HUYSYNC_HAVE_BLUEZ_BACKEND)
    p.receivers = backends::mpris::make_receiver_monitor();
#endif
  }
  services.receivers = p.receivers.get();
#if defined(HUYSYNC_HAVE_MQTT)
  // Home Assistant through MQTT (P27): only when the owner turned it on and the password file is private.
  if (cfg.mqtt_enabled) {
    backends::mqtt::BridgeConfig mc;
    mc.host = cfg.mqtt_host;
    mc.port = cfg.mqtt_port;
    mc.user = cfg.mqtt_user;
    mc.names.node = cfg.mqtt_node;
    mc.names.prefix = cfg.mqtt_prefix;
    const auto secret = config_dir / "mqtt-password";
    if (const auto private_file = platform::file_is_private(secret)) {
      if (!*private_file) {
        p.mqtt_problem = "mqtt-password can be read by others: chmod 600 it";
      } else {
        std::ifstream in(secret);
        std::getline(in, mc.password);
      }
    }
    if (p.mqtt_problem.empty()) {
      p.mqtt = std::make_unique<backends::mqtt::MqttBridge>(mc, p.clock);
    } else {
      log.log(Level::kWarn, "Home Assistant (MQTT) not started", {{"reason", p.mqtt_problem}});
    }
  }
  services.mqtt_status = [&p, on = cfg.mqtt_enabled]() -> api::Json {
    api::Json j = p.mqtt ? p.mqtt->status() : api::Json{{"connected", false}};
    j["enabled"] = on;
    if (!p.mqtt_problem.empty()) j["error"] = p.mqtt_problem;
    return j;
  };
#endif
  services.config = p.config.get();
  services.on_shutdown = [stop = p.stop.get()] { stop->request(); };
#if defined(HUYSYNC_HAVE_WEBUI)
  // Read when asked: the web server is set up after the services. `p` outlives the API server.
  services.web_url = [&p]() -> std::string {
    if (!p.http) return {};
    return "http://127.0.0.1:" + std::to_string(p.http->port()) + "/#token=" + p.http->token();
  };
#endif
  api::ApiServerConfig server_config;
#if defined(HUYSYNC_HAVE_WEBUI)
  // The phone remote: pairing and device tokens. Its network listener is set up with the web server.
  const bool remote_on = o.remote || cfg.remote_enabled;
  if (remote_on) {
    p.remote = std::make_unique<api::RemoteAccess>(p.clock, p.wall, p.remotes.get(), [](std::size_t bytes) {
      std::random_device rd;  // a credential: not a seeded generator
      std::string out;
      for (std::size_t i = 0; i < bytes; ++i) out += static_cast<char>(rd() & 0xFFU);
      return out;
    });
    server_config.remote = p.remote.get();
  }
  server_config.remote_endpoint = [&p, remote_on]() {
    api::Json urls = api::Json::array();
    api::Json setup = api::Json::array();
    const bool https = !p.authority_sha256.empty();
    if (p.http && p.http->remote_port() != 0) {
      for (const auto& h : p.http->remote_hosts()) {
        urls.push_back((https ? "https://" : "http://") + h + "/");
        if (https) setup.push_back("http://" + h + "/setup");  // where a phone gets the authority first
      }
    }
    api::Json out{{"enabled", remote_on && p.http && p.http->remote_port() != 0},
                  {"port", p.http ? p.http->remote_port() : 0},
                  {"urls", urls},
                  {"https", https}};
    if (https) {
      out["setup_urls"] = setup;
      out["fingerprint"] = p.authority_sha256;
    }
    return out;
  };
#endif
  // Each zone besides main gets an engine of its own, set up as the first one.
  server_config.make_engine = [&p]() -> Result<std::shared_ptr<engine::Engine>> {
    auto e = std::make_shared<engine::Engine>(p.engine->config(), p.clock);
    e->start();
    return e;
  };
  p.server = std::make_unique<api::ApiServer>(*p.engine, p.clock, services, server_config);
#if defined(HUYSYNC_HAVE_MQTT)
  if (p.mqtt) p.server->add_transport(*p.mqtt);
#endif

  p.socket = platform::make_local_transport(p.socket_path);
  p.server->add_transport(*p.socket);
  p.server->add_transport(p.internal);
#if defined(HUYSYNC_HAVE_WEBUI)
  const bool http = o.http || cfg.http_enabled;
  if (http) {
    webui::HttpConfig hc;
    if (p.media_server) hc.media_origin = p.media_server->local_origin();
    hc.port = static_cast<std::uint16_t>(o.http_port >= 0 ? o.http_port : cfg.http_port);
    hc.static_dir = !o.webui_dir.empty() ? o.webui_dir : default_webui_dir();
    if (p.remote) {
      hc.remote_port = static_cast<std::uint16_t>(o.remote_port > 0 ? o.remote_port : cfg.remote_port);
      hc.remote_bind = o.remote_bind;
      api::RemoteAccess* r = p.remote.get();
      hc.pair = [r](std::string_view code, std::string_view name) { return r->pair(code, name); };
      hc.authorise_device = [r](std::string_view token) -> std::optional<webui::DeviceGrant> {
        const auto device = r->authorise(token);
        if (!device) return std::nullopt;
        return webui::DeviceGrant{device->id, device->name, device->scope};
      };
      hc.device_revision = [r] { return r->revision(); };
      if (p.phone_mics) {
        hc.mic_attach = [m = p.phone_mics.get()](const webui::DeviceGrant&)
            -> std::shared_ptr<backends::webaudio::StreamEndpoint> { return m->attach(); };
      }
      if (p.guests) {
        hc.stream_attach =
            [g = p.guests](
                const webui::DeviceGrant& guest) -> std::shared_ptr<backends::webaudio::StreamEndpoint> {
          return g->attach(guest.id, guest.name);
        };
      }
#if defined(HUYSYNC_HAVE_TLS)
      if (cfg.remote_tls)
        p.authority_sha256 = set_up_remote_tls(hc, config_dir / "tls", p.wall.unix_seconds(), log);
#endif
    }
    p.http = std::make_unique<webui::HttpTransport>(hc);
    p.server->add_transport(*p.http);
    if (!p.http->serves_web_ui())
      log.log(Level::kError, "the web UI is not built: its page will say so",
              {{"dir", p.http->web_ui_dir().string()},
               {"fix", "npm ci && npm run build in apps/webui, or --webui-dir"}});
  }
#endif
  return d;
}

// The owned backend: Bluetooth control, then the takeover, then the providers that play to what was taken.
Status Daemon::start_owned([[maybe_unused]] const Options& o) {
#if defined(HUYSYNC_HAVE_ALSA_BACKEND)
  Parts& p = *p_;
  Logger& log = *p.log;
#if defined(HUYSYNC_HAVE_BLUEZ_BACKEND)
  if (o.bluetooth) {
    auto bt = backends::bluez::connect_bluez();
    if (bt) {
      p.bluetooth = std::move(bt).value();
    } else {
      log.log(Level::kWarn, "Bluetooth unavailable", {{"error", bt.error().describe()}});
    }
  }
#endif
  p.ownership = make_desktop_ownership(*p.fs, *p.state_store, p.bluetooth.get(), p.clock);
  if (auto* own = p.ownership.coordinator.get()) {
    if (const auto r = device::jack_route_from_string(p.config->current().jack_route)) {
      (void)own->set_jack_route(*r);
    }
    // With --no-takeover a record left by a killed daemon is still undone, so the desktop is whole again.
    const auto s = o.takeover ? own->take_over() : own->release();
    if (!s) log.log(Level::kWarn, "takeover", {{"error", s.error().describe()}});
    log_ownership(log, *own,
                  !o.takeover ? "left the desktop's audio alone"
                  : s         ? "took over the audio outputs"
                              : "did NOT take over the audio outputs");
  } else {
    log.log(Level::kWarn, "this build cannot take the outputs from the desktop; they may be busy");
  }
  p.providers.push_back(backends::alsa::make_provider(p.clock));
#if defined(HUYSYNC_HAVE_BLUEALSA_BACKEND)
  if (p.bluetooth) p.providers.push_back(backends::bluealsa::make_provider(*p.bluetooth, p.clock));
#endif
#if defined(HUYSYNC_HAVE_PIPEWIRE_BACKEND)
  // Input only: the "HuygenSync" virtual sink other applications play into.
  if (auto s = backends::pipewire::connect(p.clock)) {
    p.pipewire = *s;
    p.loopback = backends::pipewire::make_loopback(p.pipewire);
  } else {
    log.log(Level::kWarn, "system-audio input unavailable", {{"error", s.error().describe()}});
  }
#endif
  return {};
#else
  return Error{ErrorCode::kUnsupported, "the owned backend is not built into this daemon"};
#endif
}

// Gives the outputs back, after closing every device the engine has open: some mixer controls cannot
// change while a stream is open on the card (an HDA codec's "Independent HP"). Safe to call twice.
void Daemon::release_outputs() {
  auto* own = p_->ownership.coordinator.get();
  if (own == nullptr || own->status().state != device::OwnershipState::kOwned) return;
  if (p_->engine) {
    p_->engine->stop();
    p_->engine->close_outputs();
  }
  const auto s = own->release();
  log_ownership(*p_->log, *own, s ? "gave the audio outputs back" : "could not give every output back");
}

Daemon::~Daemon() {
  if (!p_) return;
  if (p_->server) p_->server->stop();
  if (p_->engine) p_->engine->stop();
  release_outputs();  // also the path of a failed start
}

int Daemon::run() {
  Parts& p = *p_;
  Logger& log = *p.log;
  p.engine->start();
  if (auto s = p.server->start(); !s) {
    log.log(Level::kError, "cannot start the control API", {{"error", s.error().describe()}});
    p.engine->stop();
    return 1;
  }
  p.event_log = p.internal.connect();
  std::size_t outputs = 0;
  for (const auto& prov : p.providers) outputs += prov->enumerate().size();
  Fields started{{"version", std::string(util::version())},
                 {"backend", p.backend},
                 {"socket", platform::local_transport_name(p.socket_path)},
                 {"outputs", std::to_string(outputs)}};
#if defined(HUYSYNC_HAVE_WEBUI)
  if (p.http)
    started.emplace_back("http",
                         "http://127.0.0.1:" + std::to_string(p.http->port()) + "/#token=" + p.http->token());
  if (p.http && p.http->remote_port() != 0) {
    std::string where;
    for (const auto& h : p.http->remote_hosts()) where += (where.empty() ? "http://" : " http://") + h + "/";
    started.emplace_back("remote", (where.empty() ? std::string("no private network address yet") : where) +
                                       " (pair a phone: huysyncctl remote pair)");
  }
#endif
  log.log(Level::kInfo, "huysyncd started", started);

  int code = 0;
  for (;;) {
    // The timeout only paces draining the event log below.
    const std::string why = p.stop->wait(250);
    for (auto& m : p.event_log->take_all()) {
      const auto j = api::Json::parse(m, nullptr, false);
      if (j.is_discarded() || !j.contains("params")) continue;
      if (j.value("method", "") != "event") continue;
      Fields f;
      for (const auto& [k, v] : j["params"].items()) {
        if (k != "type") f.emplace_back(k, v.is_string() ? v.get<std::string>() : v.dump());
      }
      log.log(Level::kInfo, j["params"].value("type", "event"), f);
    }
    if (why.starts_with("signal ")) {
      log.log(Level::kInfo, "signal received, shutting down", {{"signal", why.substr(7)}});
      break;
    }
    if (!why.empty()) {
      log.log(Level::kInfo, why == "the API" ? "shutdown requested over the API" : "asked to stop: " + why);
      break;
    }
  }
  // Orderly: no new requests, then the engine (which joins every thread before closing any device).
  p.server->stop();
  p.engine->stop();
  release_outputs();
  log.log(Level::kInfo, "huysyncd stopped");
  return code;
}

}  // namespace huysync::daemon
