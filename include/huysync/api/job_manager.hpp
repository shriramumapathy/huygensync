// JobManager: long operations (calibration, verification) with progress events and cancellation.
// Jobs run one at a time, in submission order, on one worker thread: two clients starting overlapping
// calibrations get them one after the other, never interleaved (finding 12). Results that touch the engine
// are posted back to the control thread by the job itself.
// Thread-safety: all public methods from any thread; the event sink is called from the worker thread.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "huysync/api/protocol.hpp"

namespace huysync::api {

using JobId = std::uint64_t;

enum class JobState : std::uint8_t { kQueued, kRunning, kDone, kFailed, kCancelled };
std::string_view to_string(JobState s) noexcept;

struct JobEvent {
  JobId id = 0;
  std::string kind;
  JobState state = JobState::kQueued;
  double progress = 0.0;
  std::string message;
  Json result;
};

class JobContext {
 public:
  JobContext(JobId id, std::atomic<bool>& cancelled, std::function<void(double, std::string)> progress)
      : id_(id), cancelled_(cancelled), progress_(std::move(progress)) {}
  [[nodiscard]] JobId id() const noexcept { return id_; }
  [[nodiscard]] bool cancelled() const noexcept { return cancelled_.load(std::memory_order_acquire); }
  void progress(double fraction, std::string message) { progress_(fraction, std::move(message)); }

 private:
  JobId id_;
  std::atomic<bool>& cancelled_;
  std::function<void(double, std::string)> progress_;
};

using JobFn = std::function<Result<Json>(JobContext&)>;
using JobSink = std::function<void(const JobEvent&)>;

class JobManager {
 public:
  JobManager(JobSink sink, bool threaded);
  ~JobManager();
  JobManager(const JobManager&) = delete;
  JobManager& operator=(const JobManager&) = delete;

  void start();
  void stop();  // cancels queued and running jobs, joins the worker

  JobId submit(std::string kind, JobFn fn);
  Status cancel(JobId id);
  [[nodiscard]] std::optional<JobEvent> last_event(JobId id) const;
  // Deterministic mode: run queued jobs on the caller's thread. Returns jobs run.
  std::size_t run_pending();

 private:
  struct Job {
    JobId id;
    std::string kind;
    JobFn fn;
    std::shared_ptr<std::atomic<bool>> cancelled;
  };
  void run_one(Job& job);
  void emit(const JobEvent& ev);
  void loop(const std::stop_token& st);

  JobSink sink_;
  bool threaded_;
  mutable std::mutex mutex_;
  // Serialises submit(): id order, "queued" before the worker sees the job, and FIFO order all hold
  // together. Never taken by the worker, so the sink is not called under mutex_. The sink must not submit.
  std::mutex submit_mutex_;
  std::condition_variable_any cv_;
  std::deque<Job> queue_;
  std::map<JobId, std::shared_ptr<std::atomic<bool>>> running_;
  std::map<JobId, JobEvent> last_;
  JobId next_id_ = 1;
  std::jthread thread_;
};

}  // namespace huysync::api
