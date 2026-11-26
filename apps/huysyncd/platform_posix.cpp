// platform.hpp on Linux and other Unix: signals through a signalfd, the API's request through an eventfd,
// flock for the single instance, a Unix socket for local control, XDG directories.
#include <array>

#include <poll.h>
#include <signal.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include <unistd.h>

#include "platform.hpp"
#include "posix/instance_lock.hpp"
#include "posix/posix_filesystem.hpp"
#include "posix/unique_fd.hpp"
#include "posix/unix_socket_transport.hpp"

namespace huysync::daemon::platform {
namespace {

class PosixStopRequests final : public StopRequests {
 public:
  PosixStopRequests() {
    sigset_t mask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGINT);
    signal_.reset(::signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK));
    api_.reset(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
  }
  void request() noexcept override {
    const std::uint64_t one = 1;
    if (api_.valid()) [[maybe_unused]]
      const auto n = ::write(api_.get(), &one, sizeof(one));
  }
  std::string wait(int timeout_ms) override {
    std::array<pollfd, 2> fds{{{signal_.get(), POLLIN, 0}, {api_.get(), POLLIN, 0}}};
    ::poll(fds.data(), fds.size(), timeout_ms);
    if ((fds[0].revents & POLLIN) != 0) {
      signalfd_siginfo si{};
      [[maybe_unused]] const auto n = ::read(signal_.get(), &si, sizeof(si));
      return "signal " + std::to_string(si.ssi_signo);
    }
    if ((fds[1].revents & POLLIN) != 0) return "the API";
    return {};
  }

 private:
  backends::posix::UniqueFd signal_;
  backends::posix::UniqueFd api_;
};

class PosixInstance final : public InstanceGuard {
 public:
  explicit PosixInstance(backends::posix::InstanceLock l) : lock_(std::move(l)) {}

 private:
  backends::posix::InstanceLock lock_;
};

}  // namespace

void block_signals() {
  sigset_t mask;
  sigemptyset(&mask);
  sigaddset(&mask, SIGTERM);
  sigaddset(&mask, SIGINT);
  sigaddset(&mask, SIGPIPE);
  pthread_sigmask(SIG_BLOCK, &mask, nullptr);
}

std::unique_ptr<StopRequests> StopRequests::make() { return std::make_unique<PosixStopRequests>(); }

Result<std::unique_ptr<InstanceGuard>> lock_instance(const std::filesystem::path& state_dir) {
  auto l = backends::posix::InstanceLock::acquire(state_dir);
  if (!l) return l.error();
  return std::unique_ptr<InstanceGuard>(std::make_unique<PosixInstance>(std::move(l).value()));
}

std::unique_ptr<config::FileSystem> make_filesystem() { return backends::posix::make_posix_filesystem(); }

Result<std::unique_ptr<config::Paths>> system_paths() {
  return config::make_xdg_paths(config::process_environment());
}

std::unique_ptr<api::Transport> make_local_transport(const std::filesystem::path& socket_path) {
  return std::make_unique<backends::posix::UnixSocketTransport>(
      backends::posix::UnixSocketConfig{socket_path.string()});
}

std::string local_transport_name(const std::filesystem::path& socket_path) { return socket_path.string(); }

std::optional<bool> file_is_private(const std::filesystem::path& p) {
  struct stat st{};
  if (::stat(p.c_str(), &st) != 0) return std::nullopt;
  return (st.st_mode & 077) == 0;
}

std::string computer_name() {
  std::array<char, 256> host{};
  return ::gethostname(host.data(), host.size() - 1) == 0 ? std::string(host.data()) : std::string("huysync");
}

std::filesystem::path executable_path() {
  std::error_code ec;
  auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  return ec ? std::filesystem::path() : exe;
}

}  // namespace huysync::daemon::platform
