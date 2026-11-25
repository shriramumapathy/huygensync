// CommandExecutor: the control thread. Every request from every client runs here, one at a time, in
// arrival order (finding 12), so two clients can never interleave commands and a scan can never race a
// hot-plug. It also runs posted work (job results) and a periodic tick (telemetry).
// Contract: submit() never runs a handler on the caller's thread (unless in deterministic mode, where
// run_pending() does it on the test's thread). Handlers must not block for long; long work belongs in a job.
// A handler whose slow part runs elsewhere (opening a device) takes its reply with ctx.defer() and calls
// the Respond later, on this thread: the next request runs meanwhile, and the reply carries the request's
// id, so clients match it as they match any other.
// Every method is registered with its MethodSpec; a request is checked against it, and against the
// entitlements if there are any, before the handler sees it.
// Thread-safety: submit()/post() from any thread. Not real-time safe.
#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include "huysync/api/entitlements.hpp"
#include "huysync/api/protocol.hpp"
#include "huysync/api/schema.hpp"
#include "huysync/api/transport.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::api {

using Reply = std::function<void(std::string message)>;
class CommandExecutor;

// A reply given later. Call it once, on the control thread (post() it there from elsewhere); later calls
// do nothing. If every copy is dropped without a call (the daemon stopping with the work still out), the
// client is answered "cancelled", so no one waits for ever. A default one, or one for a notification,
// answers no one.
class Respond {
 public:
  Respond() = default;
  void operator()(Result<Json> result) const;

  struct Pending;  // the request it answers

 private:
  friend class CommandExecutor;
  friend struct CallContext;
  explicit Respond(std::shared_ptr<Pending> p) : p_(std::move(p)) {}
  std::shared_ptr<Pending> p_;
};

struct CallContext {
  ClientId client = 0;
  // Takes the reply: the handler's own return value is then ignored, and the client is answered when the
  // Respond is called. From the handler, on the control thread.
  [[nodiscard]] Respond defer() const;

  struct Deferral;  // set by the executor
  Deferral* deferral = nullptr;
};

using Handler = std::function<Result<Json>(const Args& args, const CallContext& ctx)>;

class CommandExecutor {
 public:
  CommandExecutor(util::Clock& clock, bool threaded);
  ~CommandExecutor();
  CommandExecutor(const CommandExecutor&) = delete;
  CommandExecutor& operator=(const CommandExecutor&) = delete;

  // Registration happens before start().
  void register_method(MethodSpec spec, Handler handler);
  [[nodiscard]] bool has_method(const std::string& name) const;
  // Every registered method's declaration, in name order.
  [[nodiscard]] std::vector<MethodSpec> methods() const;
  // Not owned; must outlive the executor. Absent: everything is allowed.
  void set_entitlements(const Entitlements* entitlements);
  // Runs on the control thread after each request, each posted item and each tick.
  void set_after_work(std::function<void()> fn);
  void set_tick(Duration period, std::function<void(TimePoint)> tick);

  void start();
  void stop();

  // Queue a raw request. `reply` receives the serialised response (not called for notifications).
  void submit(ClientId client, std::string raw, Reply reply);
  // Queue work to run on the control thread.
  void post(std::function<void()> fn);
  // Deterministic mode: run everything queued, then the tick if it is due. Returns items run.
  std::size_t run_pending();

  // Executes one request synchronously on the calling thread. A method that defers its reply returns ""
  // here and its later reply goes nowhere: submit() is how a client gets one.
  std::string execute(ClientId client, std::string_view raw, bool* is_notification = nullptr);

  // How long each method's handler takes on the control thread, where one slow call holds up every
  // other request: every handler is timed. Read on the control thread (a handler, or between requests).
  struct MethodTiming {
    std::uint64_t calls = 0;
    Duration slowest{0};  // on the control thread: what held up other requests
    Duration total{0};
    // For replies given later: the longest from request to reply (nothing waited on it but its caller).
    std::uint64_t deferred = 0;
    Duration slowest_reply{0};
  };
  [[nodiscard]] const std::map<std::string, MethodTiming, std::less<>>& timings() const noexcept {
    return timings_;
  }
  // Methods whose slowest call took longer than `over`, slowest first.
  [[nodiscard]] std::vector<std::pair<std::string, MethodTiming>> slow_methods(Duration over) const;

 private:
  struct Item {
    std::function<void()> fn;
  };
  void loop(const std::stop_token& st);
  bool maybe_tick();
  // Runs one request; returns its reply, or "" when there is none now (a notification, or deferred).
  std::string dispatch(ClientId client, std::string_view raw, const Reply* reply, bool* is_notification,
                       bool* is_deferred);
  void note_reply(const std::string& method, Duration took);
  friend class Respond;

  util::Clock& clock_;
  bool threaded_;
  struct Method {
    MethodSpec spec;
    Handler handler;
  };
  std::map<std::string, Method, std::less<>> handlers_;
  std::map<std::string, MethodTiming, std::less<>> timings_;
  const Entitlements* entitlements_ = nullptr;
  std::function<void()> after_work_;
  std::unique_ptr<util::Waiter> waiter_;
  std::mutex mutex_;
  std::deque<Item> queue_;
  Duration tick_period_{0};
  std::function<void(TimePoint)> tick_;
  TimePoint next_tick_{};
  std::jthread thread_;
};

}  // namespace huysync::api
