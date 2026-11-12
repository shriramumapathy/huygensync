// CommandExecutor: the control thread. Every request from every client runs here, one at a time, in
// arrival order (finding 12), so two clients can never interleave commands and a scan can never race a
// hot-plug. It also runs posted work (job results) and a periodic tick (telemetry).
// Contract: submit() never runs a handler on the caller's thread (unless in deterministic mode, where
// run_pending() does it on the test's thread). Handlers must not block for long; long work belongs in a job.
// Thread-safety: submit()/post() from any thread. Not real-time safe.
#pragma once

#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>

#include "huysync/api/protocol.hpp"
#include "huysync/api/transport.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::api {

struct CallContext {
  ClientId client = 0;
};

using Handler = std::function<Result<Json>(const Json& params, const CallContext& ctx)>;
using Reply = std::function<void(std::string message)>;

class CommandExecutor {
 public:
  CommandExecutor(util::Clock& clock, bool threaded);
  ~CommandExecutor();
  CommandExecutor(const CommandExecutor&) = delete;
  CommandExecutor& operator=(const CommandExecutor&) = delete;

  // Registration happens before start().
  void register_method(std::string name, Handler handler);
  [[nodiscard]] bool has_method(const std::string& name) const;
  void set_tick(Duration period, std::function<void(TimePoint)> tick);

  void start();
  void stop();

  // Queue a raw request. `reply` receives the serialised response (not called for notifications).
  void submit(ClientId client, std::string raw, Reply reply);
  // Queue work to run on the control thread.
  void post(std::function<void()> fn);
  // Deterministic mode: run everything queued, then the tick if it is due. Returns items run.
  std::size_t run_pending();

  // Executes one request synchronously on the calling thread (used by run_pending and the thread).
  std::string execute(ClientId client, std::string_view raw, bool* is_notification = nullptr);

 private:
  struct Item {
    std::function<void()> fn;
  };
  void loop(const std::stop_token& st);
  void maybe_tick();

  util::Clock& clock_;
  bool threaded_;
  std::map<std::string, Handler, std::less<>> handlers_;
  std::unique_ptr<util::Waiter> waiter_;
  std::mutex mutex_;
  std::deque<Item> queue_;
  Duration tick_period_{0};
  std::function<void(TimePoint)> tick_;
  TimePoint next_tick_{};
  std::jthread thread_;
};

}  // namespace huysync::api
