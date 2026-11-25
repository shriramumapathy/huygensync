#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <thread>
#include <vector>

#include "huysync/api/command_executor.hpp"
#include "huysync/api/job_manager.hpp"
#include "huysync/util/fake_clock.hpp"

using namespace huysync;
using namespace huysync::api;

TEST_CASE("finding_12_commands_are_serialised", "[api][regression]") {
  // v12 ran a 6 s calibration and popen() inside its control loop and let two threads start a scan at
  // once. Here every command from every client runs on one control thread, one at a time.
  util::FakeClock clock;
  CommandExecutor ex(clock, /*threaded=*/true);
  std::atomic<int> active{0};
  std::atomic<int> max_active{0};
  std::atomic<int> done{0};
  ex.register_method({"test.probe", "", {}}, [&](const Args&, const CallContext&) -> Result<Json> {
    const int now = ++active;
    int prev = max_active.load();
    while (now > prev && !max_active.compare_exchange_weak(prev, now)) {
    }
    for (int i = 0; i < 20; ++i) std::this_thread::yield();  // give an overlapping call every chance
    --active;
    return Json::object();
  });
  ex.start();
  constexpr int kClients = 4;
  constexpr int kEach = 300;
  {
    std::vector<std::jthread> clients;
    for (int c = 0; c < kClients; ++c) {
      clients.emplace_back([&, c] {
        for (int i = 0; i < kEach; ++i) {
          ex.submit(static_cast<ClientId>(c), R"({"jsonrpc":"2.0","id":1,"method":"test.probe"})",
                    [&](std::string) { ++done; });
        }
      });
    }
  }
  while (done.load() < kClients * kEach) std::this_thread::yield();
  ex.stop();
  REQUIRE(max_active.load() == 1);
}

TEST_CASE("two clients' overlapping long jobs are serialised", "[api]") {
  std::vector<JobEvent> events;
  std::mutex m;
  JobManager jobs(
      [&](const JobEvent& e) {
        const std::lock_guard lock(m);
        events.push_back(e);
      },
      /*threaded=*/true);
  jobs.start();
  std::atomic<int> active{0};
  std::atomic<bool> overlapped{false};
  std::atomic<int> finished{0};
  auto work = [&](JobContext& ctx) -> Result<Json> {
    if (++active > 1) overlapped = true;
    for (int i = 0; i < 5; ++i) ctx.progress(i / 5.0, "working");
    --active;
    ++finished;
    return Json{{"job", ctx.id()}};
  };
  JobId a = 0;
  JobId b = 0;
  {
    std::jthread c1([&] { a = jobs.submit("calibration", work); });
    std::jthread c2([&] { b = jobs.submit("calibration", work); });
  }
  while (finished.load() < 2) std::this_thread::yield();
  jobs.stop();
  REQUIRE_FALSE(overlapped.load());
  REQUIRE(jobs.last_event(a)->state == JobState::kDone);
  REQUIRE(jobs.last_event(b)->state == JobState::kDone);
  // Each job's events: queued, running, progress..., done; and the second one starts after the first ends.
  std::size_t first_done = 0;
  std::size_t second_running = 0;
  const JobId first = std::min(a, b);
  const JobId second = std::max(a, b);
  for (std::size_t i = 0; i < events.size(); ++i) {
    if (events[i].id == first && events[i].state == JobState::kDone) first_done = i;
    if (events[i].id == second && events[i].state == JobState::kRunning && second_running == 0)
      second_running = i;
  }
  REQUIRE(second_running > first_done);
}

TEST_CASE("jobs can be cancelled and failures are reported", "[api]") {
  JobManager jobs(nullptr, /*threaded=*/false);
  const JobId a = jobs.submit("x", [](JobContext& c) -> Result<Json> {
    return c.cancelled() ? Result<Json>(Error{ErrorCode::kCancelled}) : Result<Json>(Json::object());
  });
  REQUIRE(jobs.cancel(a).ok());
  const JobId b =
      jobs.submit("y", [](JobContext&) -> Result<Json> { return Error{ErrorCode::kTimeout, "mic silent"}; });
  jobs.run_pending();
  REQUIRE(jobs.last_event(a)->state == JobState::kCancelled);
  REQUIRE(jobs.last_event(b)->state == JobState::kFailed);
  REQUIRE(jobs.last_event(b)->message == "timeout: mic silent");
  REQUIRE(jobs.cancel(b).error().code == ErrorCode::kNotFound);
}

TEST_CASE("a handler exception is contained to its request", "[api]") {
  util::FakeClock clock;
  CommandExecutor ex(clock, false);
  ex.register_method({"boom", "", {}}, [](const Args&, const CallContext&) -> Result<Json> {
    throw std::runtime_error("bug");
  });
  const auto reply = Json::parse(ex.execute(1, R"({"jsonrpc":"2.0","id":5,"method":"boom"})"));
  REQUIRE(reply["error"]["data"]["kind"] == "internal");
  REQUIRE(reply["id"] == 5);
}

TEST_CASE("executor_timing_every_handler_is_timed_and_slow_ones_are_named", "[api]") {
  // One slow handler holds up every other request on the control thread; the daemon reports which.
  util::FakeClock clock;
  CommandExecutor ex(clock, /*threaded=*/false);
  ex.register_method({"test.slow", "", {}}, [&](const Args&, const CallContext&) -> Result<Json> {
    clock.advance(std::chrono::milliseconds(30));  // opening a device, writing a file
    return Json::object();
  });
  ex.register_method({"test.fast", "", {}}, [&](const Args&, const CallContext&) -> Result<Json> {
    clock.advance(std::chrono::microseconds(200));
    return Json::object();
  });
  for (int i = 0; i < 3; ++i) {
    (void)ex.execute(1, R"({"jsonrpc":"2.0","id":1,"method":"test.fast"})");
  }
  (void)ex.execute(1, R"({"jsonrpc":"2.0","id":2,"method":"test.slow"})");
  REQUIRE(ex.timings().at("test.fast").calls == 3);
  REQUIRE(ex.timings().at("test.slow").slowest == std::chrono::milliseconds(30));
  const auto slow = ex.slow_methods(std::chrono::milliseconds(5));
  REQUIRE(slow.size() == 1);
  REQUIRE(slow.front().first == "test.slow");
}
