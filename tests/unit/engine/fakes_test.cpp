#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include "huysync/util/fake_clock.hpp"

#include "fake/fake_mic.hpp"
#include "fake/fake_output.hpp"
#include "fake/fake_provider.hpp"
#include "fake/fake_source.hpp"

using namespace huysync;
using namespace huysync::backends::fake;
using namespace std::chrono_literals;

TEST_CASE("FakeOutput consumes at its true rate and reports a granular pointer", "[fake]") {
  util::FakeClock clock;
  FakeOutputConfig c;
  c.info.id = DeviceId{"x"};
  c.native_rate = 48000;
  c.ppm = 100;
  c.pointer_granularity = 64;
  FakeOutput f(c, clock);
  REQUIRE(f.open(device::StreamRequest{}).ok());
  std::vector<float> buf(2 * 4800, 0.1F);
  REQUIRE(*f.write(buf) == 4800);
  clock.advance(50ms);
  const auto t = f.timing();
  const double consumed = 0.05 * 48000 * 1.0001;  // 2400.24
  REQUIRE(t.frames_written == 4800);
  REQUIRE(t.frames_queued == 4800 - 2368);  // floor(2400 / 64) * 64
  REQUIRE(f.frames_played() == static_cast<std::int64_t>(consumed));
  REQUIRE(t.xruns == 0);
}

TEST_CASE("FakeOutput underruns when starved and logs what it played", "[fake]") {
  util::FakeClock clock;
  FakeOutputConfig c;
  c.info.id = DeviceId{"x"};
  c.downstream_latency = 10ms;
  FakeOutput f(c, clock);
  REQUIRE(f.open(device::StreamRequest{}).ok());
  std::vector<float> buf(2 * 480);
  for (int i = 0; i < 480; ++i)
    buf[static_cast<std::size_t>(2 * i)] = buf[static_cast<std::size_t>(2 * i + 1)] = ramp_value(i);
  const TimePoint t0 = clock.now();
  REQUIRE(*f.write(buf) == 480);
  clock.advance(20ms);
  REQUIRE(f.timing().xruns == 1);
  // Frame 240 was consumed at t0 + 5 ms and became sound 10 ms later.
  const auto s = f.sounding(t0 + 15ms);
  REQUIRE(s.has_value());
  REQUIRE(std::abs(ramp_position((*s)[0]) - 240.0) < 0.01);
  REQUIRE_FALSE(f.sounding(t0 + 25ms).has_value());  // silent after the underrun
}

TEST_CASE("FakeOutput scripted disconnect, reconnect and stall", "[fake]") {
  util::FakeClock clock;
  FakeOutputConfig c;
  c.info.id = DeviceId{"x"};
  FakeOutput f(c, clock);
  REQUIRE(f.open(device::StreamRequest{}).ok());
  REQUIRE(f.wait_writable(0ms) == device::WaitResult::kReady);
  f.disconnect();
  REQUIRE(f.wait_writable(0ms) == device::WaitResult::kError);
  REQUIRE_FALSE(f.open(device::StreamRequest{}).ok());
  f.set_reconnect_at(clock.now() + 1s);
  clock.advance(1s);
  REQUIRE(f.open(device::StreamRequest{}).ok());
  std::vector<float> buf(2 * 1920);
  REQUIRE(*f.write(buf) == 1920);
  f.set_stalled(true);
  clock.advance(1s);
  REQUIRE(f.wait_writable(0ms) == device::WaitResult::kTimeout);
  f.interrupt();
  REQUIRE(f.wait_writable(1h) == device::WaitResult::kInterrupted);
}

TEST_CASE("FakeSource delivers whole frames across odd-sized reads", "[fake]") {
  util::FakeClock clock;
  FakeSourceConfig c;
  c.signal = FakeSourceConfig::Signal::kRamp;
  c.format.sample = timeline::SampleFormat::kS24;
  c.max_bytes_per_read = 7;  // never a whole frame boundary
  c.total_frames = 100;
  FakeSource s(c, clock);
  std::vector<std::byte> all;
  std::vector<std::byte> buf(64);
  for (int i = 0; i < 1000; ++i) {
    auto r = s.read(buf, 0ms);
    REQUIRE(r.ok());
    all.insert(all.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(r->bytes));
    if (r->end_of_stream) break;
  }
  REQUIRE(all.size() == 100 * 6);
  std::vector<float> f(200);
  REQUIRE(timeline::to_float(all, timeline::SampleFormat::kS24, f) == 200);
  REQUIRE(std::abs(ramp_position(f[2 * 57]) - 57.0) < 0.01);
}

TEST_CASE("FakeSource live clock with ppm error and stalls", "[fake]") {
  util::FakeClock clock;
  FakeSourceConfig c;
  c.clock = source::SourceClock::kLive;
  c.ppm = 1000;
  c.stalls.emplace_back(clock.now() + 1s, clock.now() + 2s);
  FakeSource s(c, clock);
  std::vector<std::byte> buf(1 << 20);
  REQUIRE(s.read(buf, 0ms)->bytes == 0);
  clock.advance(1500ms);
  (void)s.read(buf, 0ms);
  REQUIRE(s.frames_produced() == 48048);  // stalled since 1 s
  clock.advance(1s);
  (void)s.read(buf, 0ms);
  REQUIRE(s.frames_produced() == 120120);  // backlog delivered after the stall
}

TEST_CASE("FakeProvider enumerates, creates and notifies", "[fake]") {
  util::FakeClock clock;
  FakeProvider p(clock);
  int added = 0;
  int removed = 0;
  auto sub = p.on_change([&](device::DeviceChange c, const device::DeviceInfo&) {
    (c == device::DeviceChange::kAdded ? added : removed)++;
  });
  FakeOutputConfig c;
  c.info.id = DeviceId{"jack"};
  c.info.kind = device::DeviceKind::kJack;
  c.probe = std::make_shared<FakeOutputProbe>();
  p.add(c);
  REQUIRE(p.enumerate().size() == 1);
  auto dev = p.create(DeviceId{"jack"});
  REQUIRE(dev != nullptr);
  // The device handed out is the FakeOutput behind last_created (the same object answers info()).
  REQUIRE(p.last_created(DeviceId{"jack"}) != nullptr);
  REQUIRE(&p.last_created(DeviceId{"jack"})->info() == &dev->info());
  REQUIRE(p.create(DeviceId{"nope"}) == nullptr);
  {
    // A simulated room may hold it past its owner; it goes when both have let go.
    auto held = p.holding(DeviceId{"jack"});
    const auto probe = c.probe;
    dev.reset();
    REQUIRE_FALSE(probe->destroyed.load());
    REQUIRE(held->info().id == DeviceId{"jack"});
    held.reset();
    REQUIRE(probe->destroyed.load());
    REQUIRE(p.last_created(DeviceId{"jack"}) == nullptr);
  }
  p.remove(DeviceId{"jack"});
  REQUIRE(added == 1);
  REQUIRE(removed == 1);
  sub.reset();
  p.add(c);
  REQUIRE(added == 1);
}

TEST_CASE("FakeBluetooth runs jobs asynchronously and validates addresses", "[fake]") {
  FakeBluetooth bt;
  bt.add_nearby(
      device::BluetoothDevice{DeviceId{"AA:BB:CC:DD:EE:01"}, "Speaker", false, false, false, -40, 150ms});
  std::vector<device::BluetoothEvent> events;
  auto cb = [&](const device::BluetoothEvent& e) { events.push_back(e); };
  REQUIRE(bt.request(device::BluetoothOp::kPair, DeviceId{"AA:BB; rm -rf /"}, cb).error().code ==
          ErrorCode::kInvalidArgument);
  REQUIRE(bt.request(device::BluetoothOp::kScanStart, DeviceId{}, cb).ok());
  REQUIRE(bt.devices().empty());  // nothing happens until the job runs
  REQUIRE(bt.run_pending() == 1);
  REQUIRE(bt.devices().size() == 1);
  const DeviceId addr{"AA:BB:CC:DD:EE:01"};
  REQUIRE(bt.request(device::BluetoothOp::kConnect, addr, cb).ok());
  bt.run_pending();
  REQUIRE(events.back().phase == device::BluetoothEvent::Phase::kFailed);  // not paired yet
  bt.fail_next(device::BluetoothOp::kPair, "auth failed");
  REQUIRE(bt.request(device::BluetoothOp::kPair, addr, cb).ok());
  bt.run_pending();
  REQUIRE(events.back().message == "auth failed");
  REQUIRE_FALSE(bt.devices()[0].paired);
  REQUIRE(bt.request(device::BluetoothOp::kPair, addr, cb).ok());
  REQUIRE(bt.request(device::BluetoothOp::kConnect, addr, cb).ok());
  bt.run_pending();
  REQUIRE(bt.devices()[0].connected);
  REQUIRE(*bt.devices()[0].delay_report == 150ms);
  REQUIRE(device::is_valid_bluetooth_address("aa:bb:cc:dd:ee:ff"));
  REQUIRE_FALSE(device::is_valid_bluetooth_address("aa:bb:cc:dd:ee:f"));
}

namespace {

// What the room's microphone hears at 100 ms when the output thread last ran at 0 ms and the microphone
// is read at 200 ms, before and after the output thread catches up.
float heard_at_100ms(bool wait_for_outputs) {
  util::FakeClock clock;
  FakeOutputConfig c;
  c.info.id = DeviceId{"late"};
  c.native_rate = 48000;
  c.downstream_latency = 20ms;
  c.buffer_size = Frames{96000};
  FakeOutput out(c, clock);
  REQUIRE(out.open(device::StreamRequest{}).ok());
  std::vector<float> one_second(2 * 48000, 0.5F);
  REQUIRE(*out.write(one_second) == 48000);

  FakeMicConfig m;
  m.noise_rms = 0.0;
  m.wait_for_outputs = wait_for_outputs;
  RoomSource src;
  src.output = &out;
  src.distance_m = 0.0;
  m.sources.push_back(src);
  FakeMic mic(m, clock);
  REQUIRE(mic.open(device::StreamRequest{}).ok());

  std::vector<float> recording;
  std::vector<float> chunk(48000);
  const auto take = [&] {
    const auto r = mic.read(chunk, 0ms);
    REQUIRE(r.ok());
    recording.insert(recording.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(r->frames));
  };
  clock.advance(200ms);  // the output thread is late: nothing has called the device since the write
  take();
  if (wait_for_outputs) REQUIRE(recording.size() < 48000 * 20 / 1000);  // only what the log has settled
  (void)out.timing();                                                   // the output thread runs
  take();
  REQUIRE(recording.size() == 48000 * 200 / 1000);
  return recording[48000 * 100 / 1000];
}

}  // namespace

TEST_CASE("fake_room_01_a_late_output_thread_delays_the_recording_instead_of_silencing_it", "[fake]") {
  // Found under load: the daemon's fake room recorded silence while an output thread ran late, and the
  // calibration that listened to it failed.
  REQUIRE(heard_at_100ms(false) == 0.0F);  // the failure, kept visible
  REQUIRE(std::abs(heard_at_100ms(true) - 0.5F) < 1e-4F);
}
