#include "huysync/api/command_executor.hpp"

#include <algorithm>
#include <exception>

namespace huysync::api {

CommandExecutor::CommandExecutor(util::Clock& clock, bool threaded)
    : clock_(clock), threaded_(threaded), waiter_(clock.make_waiter()) {}

CommandExecutor::~CommandExecutor() { stop(); }

void CommandExecutor::register_method(MethodSpec spec, Handler handler) {
  std::string name = spec.name;
  handlers_[std::move(name)] = Method{std::move(spec), std::move(handler)};
}

std::vector<MethodSpec> CommandExecutor::methods() const {
  std::vector<MethodSpec> out;
  out.reserve(handlers_.size());
  for (const auto& [name, m] : handlers_) out.push_back(m.spec);
  return out;
}

void CommandExecutor::set_entitlements(const Entitlements* entitlements) { entitlements_ = entitlements; }
void CommandExecutor::set_after_work(std::function<void()> fn) { after_work_ = std::move(fn); }

bool CommandExecutor::has_method(const std::string& name) const { return handlers_.contains(name); }

void CommandExecutor::set_tick(Duration period, std::function<void(TimePoint)> tick) {
  tick_period_ = period;
  tick_ = std::move(tick);
  next_tick_ = clock_.now() + period;
}

void CommandExecutor::start() {
  if (!threaded_ || thread_.joinable()) return;
  thread_ = std::jthread([this](const std::stop_token& st) { loop(st); });
}

void CommandExecutor::stop() {
  if (!thread_.joinable()) return;
  thread_.request_stop();
  waiter_->notify();
  thread_.join();
}

void CommandExecutor::submit(ClientId client, std::string raw, Reply reply) {
  post([this, client, raw = std::move(raw), reply = std::move(reply)] {
    bool notification = false;
    std::string out = execute(client, raw, &notification);
    if (!notification && reply) reply(std::move(out));
  });
}

void CommandExecutor::post(std::function<void()> fn) {
  {
    const std::lock_guard lock(mutex_);
    queue_.push_back(Item{std::move(fn)});
  }
  waiter_->notify();
}

std::string CommandExecutor::execute(ClientId client, std::string_view raw, bool* is_notification) {
  RpcError rpc;
  auto req = parse_request(raw, &rpc);
  if (!req) return dump(make_error(nullptr, rpc.code, rpc.error));
  if (is_notification) *is_notification = req->id.is_null();
  const auto it = handlers_.find(req->method);
  if (it == handlers_.end()) {
    return dump(make_error(req->id, kMethodNotFound, Error{ErrorCode::kNotFound, "unknown method"}));
  }
  const Method& method = it->second;
  if (entitlements_ != nullptr && !entitlements_->allows(method.spec.feature())) {
    const Error e{ErrorCode::kPermission, "this feature is not included"};
    return dump(make_error(req->id, rpc_code_for(e.code), e));
  }
  const auto args = check(method.spec.params, req->params);
  if (!args) return dump(make_error(req->id, rpc_code_for(args.error().code), args.error()));
  Result<Json> result = Error{ErrorCode::kInternal};
  const TimePoint began = clock_.now();
  try {
    result = method.handler(*args, CallContext{client});
  } catch (const std::exception&) {
    // Handlers report errors through Result; an exception is a bug. Contain it to this request.
    result = Error{ErrorCode::kInternal, "internal error"};
  }
  const Duration took = clock_.now() - began;
  MethodTiming& t = timings_[req->method];
  ++t.calls;
  t.total += took;
  t.slowest = std::max(t.slowest, took);
  if (!result) return dump(make_error(req->id, rpc_code_for(result.error().code), result.error()));
  return dump(make_response(req->id, std::move(result).value()));
}

std::vector<std::pair<std::string, CommandExecutor::MethodTiming>> CommandExecutor::slow_methods(
    Duration over) const {
  std::vector<std::pair<std::string, MethodTiming>> out;
  for (const auto& [name, t] : timings_) {
    if (t.slowest > over) out.emplace_back(name, t);
  }
  std::sort(out.begin(), out.end(),
            [](const auto& a, const auto& b) { return a.second.slowest > b.second.slowest; });
  return out;
}

bool CommandExecutor::maybe_tick() {
  if (!tick_) return false;
  const TimePoint now = clock_.now();
  if (now < next_tick_) return false;
  tick_(now);
  next_tick_ += tick_period_;
  if (next_tick_ <= now) next_tick_ = now + tick_period_;
  return true;
}

std::size_t CommandExecutor::run_pending() {
  std::size_t n = 0;
  for (;;) {
    Item item;
    {
      const std::lock_guard lock(mutex_);
      if (queue_.empty()) break;
      item = std::move(queue_.front());
      queue_.pop_front();
    }
    item.fn();
    if (after_work_) after_work_();
    ++n;
  }
  if (maybe_tick() && after_work_) after_work_();
  return n;
}

void CommandExecutor::loop(const std::stop_token& st) {
  while (!st.stop_requested()) {
    run_pending();
    bool empty = false;
    {
      const std::lock_guard lock(mutex_);
      empty = queue_.empty();
    }
    if (empty) {
      const TimePoint until = tick_ ? next_tick_ : clock_.now() + std::chrono::seconds(1);
      waiter_->wait_until(until);
    }
  }
}

}  // namespace huysync::api
