#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <memory>
#include <thread>

#include "huysync/engine/engine.hpp"
#include "huysync/util/fake_clock.hpp"

#include "fake/fake_output.hpp"
#include "fake/fake_source.hpp"

using namespace huysync;
using namespace huysync::backends::fake;
using namespace std::chrono_literals;

namespace {

// Drives virtual time from a helper thread so the engine's real threads run against a FakeClock.
class ClockDriver {
 public:
  explicit ClockDriver(util::FakeClock& clock)
      : thread_([&clock](const std::stop_token& st) {
          while (!st.stop_requested()) {
            clock.advance(1ms);
            std::this_thread::yield();
          }
        }) {}

 private:
  std::jthread thread_;
};

std::unique_ptr<FakeOutput> make(util::FakeClock& clock, const std::string& id,
                                 std::shared_ptr<FakeOutputProbe> probe = nullptr) {
  FakeOutputConfig c;
  c.info.id = DeviceId{id};
  c.info.name = id;
  c.downstream_latency = 50ms;
  c.probe = std::move(probe);
  return std::make_unique<FakeOutput>(c, clock);
}

void use_source(engine::Engine& e, util::FakeClock& clock) {
  FakeSourceConfig s;
  s.signal = FakeSourceConfig::Signal::kSine;
  e.set_source(std::make_unique<FakeSource>(s, clock));
}

}  // namespace

TEST_CASE("hot add and remove while playing, 100 times", "[sim][threads]") {
  util::FakeClock clock;
  engine::Engine e(engine::EngineConfig{}, clock);
  use_source(e, clock);
  REQUIRE(e.add_output(make(clock, "keep1"), {}).ok());
  REQUIRE(e.add_output(make(clock, "keep2"), {}).ok());
  e.start();
  ClockDriver driver(clock);
  REQUIRE(e.thread_count() == 5);
  for (int i = 0; i < 100; ++i) {
    auto probe = std::make_shared<FakeOutputProbe>();
    Status s = e.add_output(make(clock, "hot", probe), {});
    while (!s && s.error().code == ErrorCode::kBusy) s = e.add_output(make(clock, "hot", probe), {});
    REQUIRE(s.ok());
    REQUIRE(e.thread_count() == 6);
    REQUIRE(e.remove_output(DeviceId{"hot"}).ok());
    REQUIRE(probe->destroyed.load());
    REQUIRE(probe->calls_after_close.load() == 0);
    REQUIRE(e.thread_count() == 5);
  }
  e.stop();
  REQUIRE(e.thread_count() == 0);
}

TEST_CASE("finding_08_no_slot_reuse", "[sim][threads][regression]") {
  // v12 copied a new Speaker over a slot whose old writer thread might still be running, leaking the old
  // PCM. Here re-adding a device builds a new object; the old one is closed and destroyed first, and was
  // never touched after close.
  util::FakeClock clock;
  engine::Engine e(engine::EngineConfig{}, clock);
  use_source(e, clock);
  e.start();
  ClockDriver driver(clock);
  auto old_probe = std::make_shared<FakeOutputProbe>();
  REQUIRE(e.add_output(make(clock, "spk", old_probe), {}).ok());
  REQUIRE(e.add_output(make(clock, "spk"), {}).error().code == ErrorCode::kAlreadyExists);
  // Let it play for a while.
  const auto start_waits = old_probe->wait_calls.load();
  while (old_probe->wait_calls.load() < start_waits + 50) std::this_thread::yield();
  REQUIRE(e.remove_output(DeviceId{"spk"}).ok());
  REQUIRE(old_probe->closed.load());
  REQUIRE(old_probe->destroyed.load());
  auto new_probe = std::make_shared<FakeOutputProbe>();
  REQUIRE(e.add_output(make(clock, "spk", new_probe), {}).ok());
  while (new_probe->wait_calls.load() < 50) std::this_thread::yield();
  REQUIRE(old_probe->calls_after_close.load() == 0);
  e.stop();
}

TEST_CASE("finding_09_threads_are_joined", "[sim][threads][regression]") {
  // v12 detached its writer threads, slept 500 ms on shutdown and closed PCMs that might still be in use.
  // Here stop() (and the destructor) request stop and join every thread before closing any device.
  util::FakeClock clock;
  std::vector<std::shared_ptr<FakeOutputProbe>> probes;
  {
    engine::Engine e(engine::EngineConfig{}, clock);
    use_source(e, clock);
    for (int i = 0; i < 4; ++i) {
      probes.push_back(std::make_shared<FakeOutputProbe>());
      REQUIRE(e.add_output(make(clock, "o" + std::to_string(i), probes.back()), {}).ok());
    }
    e.start();
    ClockDriver driver(clock);
    REQUIRE(e.thread_count() == 7);
    while (probes[3]->wait_calls.load() < 100) std::this_thread::yield();
    e.stop();  // shutdown during playback
    REQUIRE(e.thread_count() == 0);
    e.start();  // and the destructor also stops a running engine
    REQUIRE(e.thread_count() == 7);
  }
  for (const auto& p : probes) {
    REQUIRE(p->destroyed.load());
    REQUIRE(p->calls_after_close.load() == 0);
  }
}
