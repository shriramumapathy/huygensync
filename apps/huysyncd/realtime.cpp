#include "realtime.hpp"

#include <array>
#include <chrono>
#include <fstream>
#include <string_view>

#if defined(_WIN32)
// clang-format off
#include <windows.h>
#include <avrt.h>
// clang-format on
#else
#include <dirent.h>
#include <sched.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#if defined(HUYSYNC_HAVE_SDBUS)
#include <systemd/sd-bus.h>
#endif

namespace huysync::daemon {
#if defined(_WIN32)

// Windows (UNTESTED): audio threads ask MMCSS for "Pro Audio" scheduling, which needs no rights and no
// service; there are no helper threads of another library to raise.
std::string request_realtime(engine::ThreadRole role) {
  if (role == engine::ThreadRole::kSync || role == engine::ThreadRole::kSupervisor) return "normal priority";
  DWORD task = 0;
  return AvSetMmThreadCharacteristicsW(L"Pro Audio", &task) != nullptr ? std::string("MMCSS Pro Audio")
                                                                       : std::string("MMCSS refused");
}

std::string request_realtime_for(std::uint64_t, std::uint32_t) { return "not on Windows"; }

HelperThreadPromoter::HelperThreadPromoter(util::Clock& clock, Report report, Raise raise)
    : clock_(clock), report_(std::move(report)), raise_(std::move(raise)), waiter_(clock.make_waiter()) {}

HelperThreadPromoter::~HelperThreadPromoter() = default;

int HelperThreadPromoter::scan() { return 0; }

#else

namespace {
constexpr std::uint32_t kOutputPriority = 18;
// The helper threads that carry output audio, as /proc names them (at most 15 characters).
constexpr std::array<std::string_view, 1> kAudioHelpers = {"pcm-io"};
}  // namespace

std::string request_realtime(engine::ThreadRole role) {
  if (role == engine::ThreadRole::kSync || role == engine::ThreadRole::kSupervisor) return "normal priority";
  const std::uint32_t prio = role == engine::ThreadRole::kOutput ? kOutputPriority : 15;
  return request_realtime_for(static_cast<std::uint64_t>(::syscall(SYS_gettid)), prio);
}

std::string request_realtime_for(std::uint64_t tid, std::uint32_t prio) {
#if defined(HUYSYNC_HAVE_SDBUS)
  // rtkit requires a bounded RLIMIT_RTTIME so a runaway thread cannot lock up the machine.
  rlimit rl{200000, 200000};
  setrlimit(RLIMIT_RTTIME, &rl);
  sd_bus* bus = nullptr;
  if (sd_bus_open_system(&bus) < 0) return "rtkit unavailable: no system bus";
  sd_bus_error err{};
  const int r = sd_bus_call_method(bus, "org.freedesktop.RealtimeKit1", "/org/freedesktop/RealtimeKit1",
                                   "org.freedesktop.RealtimeKit1", "MakeThreadRealtime", &err, nullptr, "tu",
                                   tid, prio);
  std::string outcome = r >= 0 ? "granted priority " + std::to_string(prio)
                               : std::string("rtkit refused: ") + (err.message ? err.message : "unknown");
  sd_bus_error_free(&err);
  sd_bus_flush_close_unref(bus);
  return outcome;
#else
  (void)tid;
  (void)prio;
  return "rtkit support not built";
#endif
}

HelperThreadPromoter::HelperThreadPromoter(util::Clock& clock, Report report, Raise raise)
    : clock_(clock), report_(std::move(report)), raise_(std::move(raise)), waiter_(clock.make_waiter()) {
  thread_ = std::jthread([this](const std::stop_token& stop) {
    const std::stop_callback wake(stop, [this] { waiter_->notify(); });
    while (!stop.stop_requested()) {
      scan();
      waiter_->wait_until(clock_.now() + std::chrono::seconds(2));
    }
  });
}

HelperThreadPromoter::~HelperThreadPromoter() {
  thread_.request_stop();
  if (thread_.joinable()) thread_.join();
}

int HelperThreadPromoter::scan() {
  const std::lock_guard lock(mutex_);
  DIR* dir = ::opendir("/proc/self/task");
  if (dir == nullptr) return 0;
  int raised = 0;
  std::set<std::uint64_t> alive;
  while (const dirent* e = ::readdir(dir)) {
    const std::string_view entry = e->d_name;
    if (entry.empty() || entry.front() < '0' || entry.front() > '9') continue;
    std::uint64_t tid = 0;
    for (const char c : entry) {
      if (c < '0' || c > '9') {
        tid = 0;
        break;
      }
      tid = tid * 10 + static_cast<std::uint64_t>(c - '0');
    }
    if (tid == 0) continue;
    alive.insert(tid);
    if (seen_.contains(tid)) continue;
    std::ifstream comm("/proc/self/task/" + std::string(entry) + "/comm");
    std::string name;
    std::getline(comm, name);
    bool helper = false;
    for (const auto h : kAudioHelpers) helper = helper || name == h;
    if (!helper) continue;
    seen_.insert(tid);
    // Already real-time (someone else raised it): leave it.
    if (::sched_getscheduler(static_cast<pid_t>(tid)) != SCHED_OTHER) continue;
    const std::string outcome = raise_(tid, kOutputPriority);
    if (outcome.starts_with("granted")) ++raised;
    if (report_) report_(name, tid, outcome);
  }
  ::closedir(dir);
  std::erase_if(seen_, [&](std::uint64_t t) { return !alive.contains(t); });  // ids are reused
  return raised;
}

#endif  // _WIN32

}  // namespace huysync::daemon
