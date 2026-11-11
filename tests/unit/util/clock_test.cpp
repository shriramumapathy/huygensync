#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <thread>

#include "huysync/util/fake_clock.hpp"
#include "huysync/util/system_clock.hpp"

using namespace huysync;
using namespace std::chrono_literals;

TEST_CASE("FakeClock moves only when advanced", "[util]") {
  util::FakeClock clock;
  const TimePoint t0 = clock.now();
  REQUIRE(clock.now() == t0);
  clock.advance(5ms);
  REQUIRE(clock.now() - t0 == 5ms);
  clock.set(t0 + 1s);
  REQUIRE(clock.now() - t0 == 1s);
}

TEST_CASE("FakeClock waiter returns at once for a past deadline", "[util]") {
  util::FakeClock clock;
  auto w = clock.make_waiter();
  REQUIRE_FALSE(w->wait_until(clock.now()));
  w->notify();
  REQUIRE(w->wait_until(clock.now() + 1h));  // pending notification is consumed
}

TEST_CASE("FakeClock waiter wakes at the right virtual time", "[util]") {
  util::FakeClock clock;
  auto w = clock.make_waiter();
  const TimePoint deadline = clock.now() + 10ms;
  std::atomic<bool> done{false};
  std::atomic<bool> notified{true};
  TimePoint woke_at{};
  std::jthread t([&] {
    notified = w->wait_until(deadline);
    woke_at = clock.now();
    done.store(true);
  });
  // Advance in 1 ms virtual steps; the waiter must not wake before the deadline.
  while (!done.load()) {
    if (clock.now() < deadline) {
      clock.advance(1ms);
    } else {
      std::this_thread::yield();
    }
  }
  t.join();
  REQUIRE_FALSE(notified.load());
  REQUIRE(woke_at >= deadline);
  REQUIRE(woke_at - deadline < 1ms + 1ns);
}

TEST_CASE("FakeClock waiter can be notified from another thread", "[util]") {
  util::FakeClock clock;
  auto w = clock.make_waiter();
  std::atomic<bool> notified{false};
  {
    std::jthread t([&] { notified = w->wait_until(clock.now() + 1h); });
    w->notify();
  }
  REQUIRE(notified.load());
}

TEST_CASE("SystemClock is monotonic and its waiter honours notify", "[util]") {
  util::SystemClock clock;
  const TimePoint a = clock.now();
  const TimePoint b = clock.now();
  REQUIRE(b >= a);
  auto w = clock.make_waiter();
  w->notify();
  REQUIRE(w->wait_until(clock.now() + 1h));
}
