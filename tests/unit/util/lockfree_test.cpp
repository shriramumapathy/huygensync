#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <thread>

#include "huysync/util/mailbox.hpp"
#include "huysync/util/seqlock.hpp"
#include "huysync/util/spsc_queue.hpp"

using namespace huysync::util;

TEST_CASE("SpscQueue is FIFO and bounded", "[util]") {
  SpscQueue<int> q(4);
  REQUIRE(q.capacity() == 4);
  for (int i = 0; i < 4; ++i) REQUIRE(q.try_push(i));
  REQUIRE_FALSE(q.try_push(99));
  for (int i = 0; i < 4; ++i) REQUIRE(q.try_pop() == i);
  REQUIRE_FALSE(q.try_pop().has_value());
}

TEST_CASE("SpscQueue releases popped values on the consumer side", "[util]") {
  SpscQueue<std::shared_ptr<int>> q(2);
  auto p = std::make_shared<int>(5);
  REQUIRE(q.try_push(p));
  REQUIRE(p.use_count() == 2);
  auto out = q.try_pop();
  REQUIRE(out.has_value());
  out.reset();
  REQUIRE(p.use_count() == 1);
}

TEST_CASE("SpscQueue two-thread stress keeps order", "[util][stress]") {
  constexpr std::uint64_t kCount = 200000;
  SpscQueue<std::uint64_t> q(64);
  std::jthread producer([&] {
    for (std::uint64_t i = 0; i < kCount;) {
      if (q.try_push(i)) ++i;
    }
  });
  std::uint64_t expected = 0;
  while (expected < kCount) {
    if (auto v = q.try_pop()) {
      REQUIRE(*v == expected);
      ++expected;
    }
  }
}

namespace {
struct Pair {
  std::uint64_t a = 0;
  std::uint64_t b = 0;  // always ~a when published
  std::uint64_t pad[6]{};
};
}  // namespace

TEST_CASE("Mailbox delivers the latest complete value", "[util]") {
  Mailbox<int> m(1);
  REQUIRE(m.current() == 1);
  REQUIRE_FALSE(m.fetch());
  m.publish(2);
  m.publish(3);
  REQUIRE(m.fetch());
  REQUIRE(m.current() == 3);
  REQUIRE_FALSE(m.fetch());
}

TEST_CASE("Mailbox two-thread stress never tears", "[util][stress]") {
  Mailbox<Pair> m(Pair{0, ~std::uint64_t{0}, {}});
  constexpr std::uint64_t kCount = 200000;
  std::jthread writer([&] {
    for (std::uint64_t i = 1; i <= kCount; ++i) m.publish(Pair{i, ~i, {}});
  });
  std::uint64_t last = 0;
  while (last < kCount) {
    if (m.fetch()) {
      const Pair& p = m.current();
      REQUIRE(p.b == ~p.a);
      REQUIRE(p.a >= last);  // never goes backwards
      last = p.a;
    }
  }
}

TEST_CASE("SeqLock two-thread stress never tears", "[util][stress]") {
  SeqLock<Pair> s(Pair{0, ~std::uint64_t{0}, {}});
  constexpr std::uint64_t kCount = 200000;
  std::jthread writer([&] {
    for (std::uint64_t i = 1; i <= kCount; ++i) s.store(Pair{i, ~i, {}});
  });
  std::uint64_t last = 0;
  while (last < kCount) {
    const Pair p = s.load();
    REQUIRE(p.b == ~p.a);
    REQUIRE(p.a >= last);
    last = p.a;
  }
  REQUIRE(s.version() == kCount + 1);
}
