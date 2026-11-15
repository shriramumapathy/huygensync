#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <vector>

#include "huysync/util/fake_clock.hpp"

#include "fake/fake_output.hpp"
#include "fake/fake_source.hpp"
#include "ingest_worker.hpp"
#include "output_worker.hpp"
#include "support/alloc_counter.hpp"
#include "support/lock_counter.hpp"

using namespace huysync;
using namespace huysync::engine;
using namespace huysync::engine::detail;
using namespace std::chrono_literals;

TEST_CASE("finding_11_audio_threads_take_no_locks", "[engine][regression]") {
  // v12 held engine_lock across terminal printf and took it for every TCP chunk, so a slow SSH session
  // stalled ingest. Here one iteration of the output loop and of the ingest loop, in steady state, takes
  // no mutex and allocates nothing. (Lock counting is unavailable under sanitizers, which intercept the
  // same symbol; allocation counting still runs there.)
  util::FakeClock clock;
  timeline::TimelineRing ring(Frames{1 << 16}, 2);
  util::SeqLock<ScheduleState> schedule;
  schedule.store(ScheduleState{true, clock.now().time_since_epoch().count(), (200ms).count() * 1'000'000});

  backends::fake::FakeSourceConfig sc;
  sc.signal = backends::fake::FakeSourceConfig::Signal::kSine;
  sc.clock = source::SourceClock::kLive;
  sc.format.rate = SampleRate{44100};
  IngestWorker ingest(ring, schedule, clock, 60ms, sync::IngestControllerConfig{});
  REQUIRE(ingest.offer(std::make_unique<backends::fake::FakeSource>(sc, clock)).ok());

  backends::fake::FakeOutputConfig oc;
  oc.info.id = DeviceId{"rt"};
  oc.native_rate = 44100;
  oc.downstream_latency = 100ms;
  backends::fake::FakeOutput dev(oc, clock);
  auto channel = std::make_shared<OutputChannel>(DeviceId{"rt"}, "rt", 100ms, dsp::ChainParams{});
  WorkerConfig wc;
  wc.period = 10ms;
  wc.buffer_target = 40ms;
  wc.lost_timeout = 500ms;
  wc.crossfade = 5ms;
  wc.ring_capacity = ring.capacity();
  OutputWorker worker(dev, channel, ring, schedule, clock, wc);
  REQUIRE(worker.open().ok());

  // Warm up: fake buffers reach their steady size, the DLL locks, parameters and seeks are exercised.
  for (int i = 0; i < 3000; ++i) {
    clock.advance(1ms);
    ingest.tick(Duration{0});
    if (i == 2000) {
      dsp::ChainParams p;
      p.gain = 0.5F;
      channel->params.publish(p);
      channel->command.publish(SyncCommand{0.0005, 480.0, 1});
    }
    REQUIRE(worker.step(Duration{0}));
  }
  std::size_t allocs = 0;
  std::size_t locks = 0;
  for (int i = 0; i < 2000; ++i) {
    clock.advance(1ms);
    if (i == 1000) channel->command.publish(SyncCommand{-0.0005, -960.0, 2});
    // A jump addressed to a position a little ahead: made inside a later block, split where it is due.
    if (i == 1500) {
      channel->command.publish(SyncCommand{0.0, 480.0, 3, channel->timing.load().next_position + 700.0});
    }
    test::arm_alloc_counter();
    test::arm_lock_counter();
    ingest.tick(Duration{0});
    const bool ok = worker.step(Duration{0});
    locks += test::disarm_lock_counter();
    allocs += test::disarm_alloc_counter();
    REQUIRE(ok);
  }
  REQUIRE(allocs == 0);
  if (test::lock_counter_available()) {
    REQUIRE(locks == 0);
  } else {
    WARN("lock counting skipped under sanitizers");
  }
  REQUIRE(channel->timing.load().seek_ack == 3);
}
