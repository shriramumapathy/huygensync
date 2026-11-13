#include "huysync/api/job_manager.hpp"

#include <exception>

namespace huysync::api {

std::string_view to_string(JobState s) noexcept {
  switch (s) {
    case JobState::kQueued:
      return "queued";
    case JobState::kRunning:
      return "running";
    case JobState::kDone:
      return "done";
    case JobState::kFailed:
      return "failed";
    case JobState::kCancelled:
      return "cancelled";
  }
  return "unknown";
}

JobManager::JobManager(JobSink sink, bool threaded) : sink_(std::move(sink)), threaded_(threaded) {}

JobManager::~JobManager() { stop(); }

void JobManager::start() {
  if (!threaded_ || thread_.joinable()) return;
  thread_ = std::jthread([this](const std::stop_token& st) { loop(st); });
}

void JobManager::stop() {
  {
    const std::lock_guard lock(mutex_);
    for (auto& [id, flag] : running_) flag->store(true);
    for (auto& j : queue_) j.cancelled->store(true);
  }
  if (thread_.joinable()) {
    thread_.request_stop();
    cv_.notify_all();
    thread_.join();
  }
}

void JobManager::emit(const JobEvent& ev) {
  {
    const std::lock_guard lock(mutex_);
    last_[ev.id] = ev;
  }
  if (sink_) sink_(ev);
}

JobId JobManager::submit(std::string kind, JobFn fn) {
  const std::lock_guard submitting(submit_mutex_);
  JobEvent ev;
  {
    const std::lock_guard lock(mutex_);
    ev.id = next_id_++;
  }
  ev.kind = kind;
  // "queued" goes out before the worker can see the job: otherwise a fast job could finish first and the
  // late "queued" event would overwrite "done" (found by TSan scheduling in the gate). submit_mutex_ keeps
  // concurrent submissions in id order through all three steps, so the queue stays FIFO by id.
  emit(ev);
  {
    const std::lock_guard lock(mutex_);
    queue_.push_back(Job{ev.id, std::move(kind), std::move(fn), std::make_shared<std::atomic<bool>>(false)});
  }
  cv_.notify_all();
  return ev.id;
}

Status JobManager::cancel(JobId id) {
  const std::lock_guard lock(mutex_);
  if (const auto it = running_.find(id); it != running_.end()) {
    it->second->store(true, std::memory_order_release);
    return ok_status();
  }
  for (auto& j : queue_) {
    if (j.id == id) {
      j.cancelled->store(true, std::memory_order_release);
      return ok_status();
    }
  }
  return Error{ErrorCode::kNotFound, "no such job, or it has finished"};
}

std::optional<JobEvent> JobManager::last_event(JobId id) const {
  const std::lock_guard lock(mutex_);
  const auto it = last_.find(id);
  if (it == last_.end()) return std::nullopt;
  return it->second;
}

void JobManager::run_one(Job& job) {
  JobEvent ev;
  ev.id = job.id;
  ev.kind = job.kind;
  if (job.cancelled->load()) {
    ev.state = JobState::kCancelled;
    emit(ev);
    return;
  }
  {
    const std::lock_guard lock(mutex_);
    running_[job.id] = job.cancelled;
  }
  ev.state = JobState::kRunning;
  emit(ev);
  // Progress is reported at most every 5 % (or when the message changes), so clients and logs are not
  // flooded by a job that reports on every step.
  double last_progress = -1.0;
  std::string last_message;
  JobContext ctx(job.id, *job.cancelled, [&](double f, std::string msg) {
    if (f - last_progress < 0.05 && msg == last_message) return;
    last_progress = f;
    last_message = msg;
    JobEvent p = ev;
    p.progress = f;
    p.message = std::move(msg);
    emit(p);
  });
  Result<Json> r = Error{ErrorCode::kInternal};
  try {
    r = job.fn(ctx);
  } catch (const std::exception&) {
    r = Error{ErrorCode::kInternal, "job failed unexpectedly"};
  }
  {
    const std::lock_guard lock(mutex_);
    running_.erase(job.id);
  }
  if (r) {  // a job that finished is done, even if a cancel arrived after its last check
    ev.state = JobState::kDone;
    ev.progress = 1.0;
    ev.result = std::move(r).value();
  } else if (job.cancelled->load()) {
    ev.state = JobState::kCancelled;
  } else {
    ev.state = JobState::kFailed;
    ev.message = r.error().describe();
  }
  emit(ev);
}

std::size_t JobManager::run_pending() {
  std::size_t n = 0;
  for (;;) {
    Job job;
    {
      const std::lock_guard lock(mutex_);
      if (queue_.empty()) break;
      job = std::move(queue_.front());
      queue_.pop_front();
    }
    run_one(job);
    ++n;
  }
  return n;
}

void JobManager::loop(const std::stop_token& st) {
  while (!st.stop_requested()) {
    Job job;
    {
      std::unique_lock lock(mutex_);
      cv_.wait(lock, st, [&] { return !queue_.empty(); });
      if (st.stop_requested()) break;
      job = std::move(queue_.front());
      queue_.pop_front();
    }
    run_one(job);
  }
  // Report anything still queued as cancelled.
  run_pending();
}

}  // namespace huysync::api
