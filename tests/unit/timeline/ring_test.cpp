#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "huysync/timeline/timeline_ring.hpp"

using namespace huysync;
using namespace huysync::timeline;

namespace {
// Stereo frames whose samples encode their own position: L = pos, R = -pos (exact in float below 2^24).
std::vector<float> ramp(std::int64_t start, std::int64_t frames) {
  std::vector<float> v(static_cast<std::size_t>(frames) * 2);
  for (std::int64_t i = 0; i < frames; ++i) {
    v[static_cast<std::size_t>(2 * i)] = static_cast<float>((start + i) % 1000000);
    v[static_cast<std::size_t>(2 * i + 1)] = -static_cast<float>((start + i) % 1000000);
  }
  return v;
}
}  // namespace

TEST_CASE("ring wraps around correctly", "[timeline]") {
  TimelineRing ring(Frames{8}, 2);
  REQUIRE(ring.capacity() == Frames{8});
  for (int block = 0; block < 5; ++block) ring.write(ramp(block * 3, 3));
  REQUIRE(ring.write_position() == TimelinePos{15});
  std::vector<float> out(2 * 8);
  const auto r = ring.read(TimelinePos{7}, out);
  REQUIRE_FALSE(r.overrun);
  REQUIRE(r.frames_available == 8);
  REQUIRE(out == ramp(7, 8));
}

TEST_CASE("multiple readers at different offsets see the same data", "[timeline]") {
  TimelineRing ring(Frames{1024}, 2);
  ring.write(ramp(0, 600));
  TimelineReader a(ring, TimelinePos{0});
  TimelineReader b(ring, TimelinePos{250});
  std::vector<float> out(2 * 100);
  REQUIRE(a.read(out).frames_available == 100);
  REQUIRE(out == ramp(0, 100));
  REQUIRE(b.read(out).frames_available == 100);
  REQUIRE(out == ramp(250, 100));
  REQUIRE(a.position() == TimelinePos{100});
  REQUIRE(b.position() == TimelinePos{350});
}

TEST_CASE("frames not yet written read as silence and are reported", "[timeline]") {
  TimelineRing ring(Frames{64}, 2);
  ring.write(ramp(0, 10));
  std::vector<float> out(2 * 20, 7.0F);
  const auto r = ring.read(TimelinePos{5}, out);
  REQUIRE_FALSE(r.overrun);
  REQUIRE(r.frames_available == 5);
  for (std::size_t i = 10; i < out.size(); ++i) REQUIRE(out[i] == 0.0F);
}

TEST_CASE("positions beyond 2^32 frames work", "[timeline]") {
  TimelineRing ring(Frames{16}, 2);
  const TimelinePos far{(std::int64_t{1} << 32) + 5};
  ring.skip_to(far);
  REQUIRE(ring.write_position() == far);
  ring.write(ramp(far.value(), 4));
  std::vector<float> out(2 * 4);
  const auto r = ring.read(far, out);
  REQUIRE_FALSE(r.overrun);
  REQUIRE(out == ramp(far.value(), 4));
  // The silence written by skip_to() is still readable just before.
  REQUIRE_FALSE(ring.read(far - Frames{4}, out).overrun);
}

TEST_CASE("finding_14_slow_reader_does_not_drop_audio_for_others", "[timeline][regression]") {
  TimelineRing ring(Frames{64}, 2);
  TimelineReader slow(ring, TimelinePos{0});
  TimelineReader fast(ring, TimelinePos{0});
  std::vector<float> out(2 * 16);
  for (int i = 0; i < 20; ++i) {
    ring.write(ramp(i * 16, 16));  // the writer never waits for anyone
    const auto r = fast.read(out);
    REQUIRE_FALSE(r.overrun);
    REQUIRE(out == ramp(i * 16, 16));
  }
  REQUIRE(ring.write_position() == TimelinePos{320});
  // The slow reader is 320 frames behind a 64-frame ring: it alone sees the overrun.
  const auto r = slow.read(out);
  REQUIRE(r.overrun);
  for (float s : out) REQUIRE(s == 0.0F);
}

TEST_CASE("finding_15_positions_never_underflow", "[timeline][regression]") {
  TimelineRing ring(Frames{64}, 2);
  ring.write(ramp(0, 8));
  // A rewind just after start asks for frames before 0: silence, not a wrapped index into old data.
  TimelineReader r(ring, TimelinePos{-5});
  std::vector<float> out(2 * 8);
  const auto res = r.read(out);
  REQUIRE_FALSE(res.overrun);
  REQUIRE(res.frames_available == 8);
  for (std::size_t i = 0; i < 10; ++i) REQUIRE(out[i] == 0.0F);
  REQUIRE(out[10] == 0.0F);  // frame 0 is ramp value 0
  REQUIRE(out[12] == 1.0F);
  REQUIRE(r.position() == TimelinePos{3});
  const TimelinePos before = TimelinePos{0} - Frames{100};
  REQUIRE(before.value() == -100);  // signed: no wrap to 2^64 - 100
}

TEST_CASE("finding_10_no_unsynchronised_shared_state", "[timeline][regression][stress]") {
  // A writer and two readers hammer the ring concurrently. Run under TSan this proves the sharing is
  // well-defined; the content check proves no reader accepts a torn or overwritten frame.
  TimelineRing ring(Frames{256}, 2);
  constexpr std::int64_t kTotal = 400000;
  std::atomic<bool> bad{false};
  std::jthread writer([&] {
    std::vector<float> block;
    for (std::int64_t pos = 0; pos < kTotal; pos += 32) {
      block = ramp(pos, 32);
      ring.write(block);
    }
  });
  auto reader_fn = [&](std::int64_t lag) {
    std::vector<float> out(2 * 16);
    while (ring.write_position().value() < kTotal) {
      const TimelinePos at = ring.write_position() - Frames{lag};
      const auto r = ring.read(at, out);
      if (r.overrun) continue;
      for (std::int64_t i = 0; i < r.frames_available; ++i) {
        const std::int64_t p = at.value() + i;
        if (p < 0) continue;
        const auto idx = static_cast<std::size_t>(2 * i);
        if (out[idx] != static_cast<float>(p % 1000000) || out[idx + 1] != -out[idx]) bad = true;
      }
    }
  };
  std::jthread r1(reader_fn, 40);
  std::jthread r2(reader_fn, 250);  // close to the ring size: frequently overrun, must detect it
  writer.join();
  r1.join();
  r2.join();
  REQUIRE_FALSE(bad.load());
}
