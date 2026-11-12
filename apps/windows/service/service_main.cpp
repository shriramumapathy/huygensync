// UNTESTED: written on Linux, never compiled locally.
// huysync-service: the Windows service hosting the core (architecture section 13). It is the Windows
// composition root: WASAPI outputs, WinRT Bluetooth, the default capture endpoint for calibration, WASAPI
// loopback as the system-audio source, stores under %AppData%/%LocalAppData%, and a named-pipe control
// transport for huysyncctl and the tray app. Audio threads get MMCSS "Pro Audio" scheduling.
//   huysync-service.exe            run under the Service Control Manager
//   huysync-service.exe --console  run in the foreground (Ctrl+C stops)
// Windows headers depend on each other's order; keep the formatter from sorting them.
// clang-format off
#include <windows.h>
#include <objbase.h>
#include <avrt.h>
// clang-format on

#include <atomic>
#include <cstdio>
#include <memory>
#include <string>

#include "huysync/api/acoustic_calibrator.hpp"
#include "huysync/api/api_server.hpp"
#include "huysync/config/config_service.hpp"
#include "huysync/config/device_database.hpp"
#include "huysync/config/paths.hpp"
#include "huysync/config/profile_store.hpp"
#include "huysync/util/system_clock.hpp"
#include "huysync/util/wall_clock.hpp"

#include "default_source_factory.hpp"
#include "wasapi/wasapi_backend.hpp"
#include "winpipe/named_pipe_transport.hpp"
#include "winrt_bt/winrt_bluetooth.hpp"

namespace {

using namespace huysync;

SERVICE_STATUS_HANDLE g_status_handle = nullptr;  // NOLINT: required by the SCM callback interface
HANDLE g_stop_event = nullptr;                    // NOLINT: required by the SCM callback interface

void report(DWORD state) {
  if (g_status_handle == nullptr) return;
  SERVICE_STATUS s{};
  s.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
  s.dwCurrentState = state;
  s.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
  SetServiceStatus(g_status_handle, &s);
}

// Each engine thread joins COM's multithreaded apartment; audio threads also ask MMCSS for "Pro Audio".
void on_thread_start(engine::ThreadRole role) {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  if (role == engine::ThreadRole::kOutput || role == engine::ThreadRole::kIngest) {
    DWORD task = 0;
    AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
  }
}

int run() {
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  util::SystemClock clock;
  util::SystemWallClock wall;
  auto paths = config::make_windows_paths(config::process_environment());
  if (!paths) return 1;
  auto fs = config::make_std_filesystem();
  (void)fs->create_directories((*paths)->config_dir());
  (void)fs->create_directories((*paths)->state_dir());
  config::FileStore config_store(*fs, (*paths)->config_dir());
  config::FileStore state_store(*fs, (*paths)->state_dir());
  config::FileConfigService cfg_service(config_store);
  (void)cfg_service.load();
  config::TomlProfileStore profiles(state_store);
  config::DeviceDatabase db(state_store, wall);
  if (!db.load()) (void)db.quarantine_and_reset();
  const auto cfg = cfg_service.current();

  engine::EngineConfig ec;
  ec.latency_mode = cfg.latency_mode;
  if (cfg.latency_ms) ec.custom_latency = from_ms(*cfg.latency_ms);
  ec.quality = cfg.resampler_quality;
  ec.on_thread_start = &on_thread_start;
  engine::Engine engine(ec, clock);

  auto provider = backends::wasapi::make_provider(clock);
  auto loopback = backends::wasapi::make_loopback(clock);
  auto bluetooth = backends::winrt_bt::make_manager();
  sources::CaptureFactory capture = [&clock] { return backends::wasapi::open_default_capture(clock); };
  sources::DefaultSourceFactory sources({}, capture, loopback.get());
  api::AcousticCalibrator calibrator(engine, clock, capture);

  api::Services services;
  services.providers.push_back(provider.get());
  services.bluetooth = bluetooth ? bluetooth->get() : nullptr;
  services.sources = &sources;
  services.profiles = &profiles;
  services.latencies = &db;
  services.calibration = &calibrator;
  services.config = &cfg_service;
  services.on_shutdown = [] { SetEvent(g_stop_event); };

  backends::winpipe::NamedPipeTransport pipe(backends::winpipe::default_pipe_name());
  api::ApiServer server(engine, clock, services);
  server.add_transport(pipe);
  engine.start();
  if (!server.start()) return 1;
  report(SERVICE_RUNNING);
  WaitForSingleObject(g_stop_event, INFINITE);
  report(SERVICE_STOP_PENDING);
  server.stop();
  engine.stop();  // joins every thread before any device closes
  CoUninitialize();
  return 0;
}

DWORD WINAPI control_handler(DWORD control, DWORD, LPVOID, LPVOID) {
  if (control == SERVICE_CONTROL_STOP || control == SERVICE_CONTROL_SHUTDOWN) {
    report(SERVICE_STOP_PENDING);
    SetEvent(g_stop_event);
  }
  return NO_ERROR;
}

void WINAPI service_main(DWORD, LPWSTR*) {
  g_status_handle = RegisterServiceCtrlHandlerExW(L"HuygenSync", &control_handler, nullptr);
  report(SERVICE_START_PENDING);
  const int code = run();
  SERVICE_STATUS s{};
  s.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
  s.dwCurrentState = SERVICE_STOPPED;
  s.dwWin32ExitCode = code == 0 ? NO_ERROR : ERROR_SERVICE_SPECIFIC_ERROR;
  s.dwServiceSpecificExitCode = static_cast<DWORD>(code);
  SetServiceStatus(g_status_handle, &s);
}

BOOL WINAPI console_handler(DWORD) {
  SetEvent(g_stop_event);
  return TRUE;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  g_stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (argc > 1 && std::wstring(argv[1]) == L"--console") {
    SetConsoleCtrlHandler(&console_handler, TRUE);
    return run();
  }
  SERVICE_TABLE_ENTRYW table[] = {{const_cast<LPWSTR>(L"HuygenSync"), &service_main}, {nullptr, nullptr}};
  return StartServiceCtrlDispatcherW(table) ? 0 : 1;
}
