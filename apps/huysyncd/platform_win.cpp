// UNTESTED: written on Linux, never compiled locally.
// platform.hpp on Windows: Ctrl+C, the console closing or the system shutting down end the daemon through
// a console control handler; a named mutex keeps it to one copy per state directory; the named pipe of this
// user is the local control channel; %APPDATA% and %LOCALAPPDATA% are its directories.
// Windows headers depend on each other's order; keep the formatter from sorting them.
// clang-format off
#include <windows.h>
// clang-format on

#include <atomic>
#include <functional>
#include <mutex>

#include "platform.hpp"
#include "winpipe/named_pipe_transport.hpp"

namespace huysync::daemon::platform {
namespace {

// The console control handler is a plain function: it reaches the one StopRequests through this.
std::atomic<HANDLE> g_console_event{nullptr};  // NOLINT: required by the console handler interface
std::atomic<DWORD> g_console_signal{0};        // NOLINT: which control it was

BOOL WINAPI on_console(DWORD control) {
  g_console_signal = control;
  if (HANDLE e = g_console_event.load(); e != nullptr) SetEvent(e);
  return TRUE;  // handled: the main loop stops in order (for CTRL_CLOSE_EVENT Windows waits a few seconds)
}

class WinStopRequests final : public StopRequests {
 public:
  WinStopRequests()
      : console_(CreateEventW(nullptr, TRUE, FALSE, nullptr)),
        api_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
    g_console_event = console_;
    SetConsoleCtrlHandler(&on_console, TRUE);
  }
  ~WinStopRequests() override {
    SetConsoleCtrlHandler(&on_console, FALSE);
    g_console_event = nullptr;
    CloseHandle(console_);
    CloseHandle(api_);
  }
  WinStopRequests(const WinStopRequests&) = delete;
  WinStopRequests& operator=(const WinStopRequests&) = delete;

  void request() noexcept override { SetEvent(api_); }
  std::string wait(int timeout_ms) override {
    const HANDLE both[2] = {console_, api_};
    const DWORD r =
        WaitForMultipleObjects(2, both, FALSE, timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms));
    if (r == WAIT_OBJECT_0) return "signal " + std::to_string(g_console_signal.load());
    if (r == WAIT_OBJECT_0 + 1) return "the API";
    return {};
  }

 private:
  HANDLE console_;
  HANDLE api_;
};

class WinInstance final : public InstanceGuard {
 public:
  explicit WinInstance(HANDLE h) : h_(h) {}
  ~WinInstance() override { CloseHandle(h_); }
  WinInstance(const WinInstance&) = delete;
  WinInstance& operator=(const WinInstance&) = delete;

 private:
  HANDLE h_;
};

}  // namespace

void block_signals() {}

std::unique_ptr<StopRequests> StopRequests::make() { return std::make_unique<WinStopRequests>(); }

// One copy per state directory: a mutex in this session named after the directory (backslashes are not
// allowed in the name; a hash of the path keeps it short).
Result<std::unique_ptr<InstanceGuard>> lock_instance(const std::filesystem::path& state_dir) {
  const std::wstring name =
      L"Local\\HuygenSync-" + std::to_wstring(std::hash<std::wstring>{}(state_dir.wstring()));
  HANDLE h = CreateMutexW(nullptr, TRUE, name.c_str());
  if (h == nullptr) return Error{ErrorCode::kIo, "cannot make the instance lock"};
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    CloseHandle(h);
    return Error{ErrorCode::kBusy, "another huysyncd is already running for " + state_dir.string()};
  }
  return std::unique_ptr<InstanceGuard>(std::make_unique<WinInstance>(h));
}

std::unique_ptr<config::FileSystem> make_filesystem() { return config::make_std_filesystem(); }

Result<std::unique_ptr<config::Paths>> system_paths() {
  return config::make_windows_paths(config::process_environment());
}

std::unique_ptr<api::Transport> make_local_transport(const std::filesystem::path&) {
  return std::make_unique<backends::winpipe::NamedPipeTransport>(backends::winpipe::default_pipe_name());
}

std::string local_transport_name(const std::filesystem::path&) {
  return backends::winpipe::default_pipe_name();
}

std::optional<bool> file_is_private(const std::filesystem::path& p) {
  std::error_code ec;
  if (!std::filesystem::exists(p, ec)) return std::nullopt;
  return true;  // in the user's own profile; its permissions are the user's
}

std::string computer_name() {
  wchar_t name[256] = {};
  DWORD size = 256;
  if (!GetComputerNameExW(ComputerNameDnsHostname, name, &size)) return "huysync";
  char out[512] = {};
  WideCharToMultiByte(CP_UTF8, 0, name, -1, out, sizeof(out), nullptr, nullptr);
  return out;
}

std::filesystem::path executable_path() {
  wchar_t buf[MAX_PATH];
  const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
  return n == 0 ? std::filesystem::path() : std::filesystem::path(std::wstring(buf, n));
}

}  // namespace huysync::daemon::platform
