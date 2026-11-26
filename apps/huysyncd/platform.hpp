// What huysyncd needs from the operating system that is not audio: being asked to stop, being the only
// copy running, the local control channel, the filesystem, its directories, this computer's name. One
// implementation for Unix (platform_posix.cpp) and one for Windows (platform_win.cpp, UNTESTED), so the one
// daemon (daemon.cpp) runs on both (docs/WINDOWS_PLAN.md, W2 step 3).
// Thread-safety: StopRequests::request may be called from any thread; the rest from the main thread.
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "huysync/api/transport.hpp"
#include "huysync/config/filesystem.hpp"
#include "huysync/config/paths.hpp"
#include "huysync/util/result.hpp"

namespace huysync::daemon::platform {

// Unix: block SIGTERM, SIGINT and SIGPIPE before any thread exists, so only StopRequests sees them. Windows:
// nothing to do.
void block_signals();

// How the daemon is asked to stop: a signal (Unix), Ctrl+C or the console closing (Windows), or the API's
// engine.shutdown (request()).
class StopRequests {
 public:
  static std::unique_ptr<StopRequests> make();
  virtual ~StopRequests() = default;
  virtual void request() noexcept = 0;
  // Waits up to `timeout_ms` for a request. Empty when none came; else what it was ("signal 15", "the API").
  virtual std::string wait(int timeout_ms) = 0;
};

// Held while the daemon runs: a second copy over the same state directory is refused.
class InstanceGuard {
 public:
  virtual ~InstanceGuard() = default;
};
Result<std::unique_ptr<InstanceGuard>> lock_instance(const std::filesystem::path& state_dir);

std::unique_ptr<config::FileSystem> make_filesystem();
// The system's directories: XDG on Unix, %APPDATA% and %LOCALAPPDATA% on Windows.
Result<std::unique_ptr<config::Paths>> system_paths();

// The local control channel huysyncctl and the tray talk to: a Unix socket at `socket_path`, or on Windows
// the named pipe of this user (socket_path unused).
std::unique_ptr<api::Transport> make_local_transport(const std::filesystem::path& socket_path);
// What the local channel is called, for the log: the socket's path, or the pipe's name.
std::string local_transport_name(const std::filesystem::path& socket_path);

// Whether a file of secrets is readable by its owner only: nothing when it is not there. Unix: no group or
// other bits. Windows: true (it lives in the user's own profile, whose permissions are the user's).
std::optional<bool> file_is_private(const std::filesystem::path& p);

// This computer's host name, for the phone remote's certificate ("huysync" when it cannot be read).
std::string computer_name();
// Where this program is, for finding the web UI installed next to it; empty when it cannot be told.
std::filesystem::path executable_path();

}  // namespace huysync::daemon::platform
