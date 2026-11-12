#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include "timeline_fetcher.hpp"

using namespace huysync;
using namespace huysync::engine::detail;

TEST_CASE("fetcher reads consecutive timeline frames", "[engine]") {
  timeline::TimelineRing ring(Frames{1024}, 2);
  std::vector<float> data(2 * 600);
  for (int i = 0; i < 600; ++i)
    data[static_cast<std::size_t>(2 * i)] = data[static_cast<std::size_t>(2 * i + 1)] = static_cast<float>(i);
  ring.write(data);
  TimelineFetcher f(ring, 16);
  f.start_at(100);
  std::vector<float> out(2 * 50);
  f.fetch(out);
  REQUIRE(out[0] == 100.0F);
  REQUIRE(out[98] == 149.0F);
  REQUIRE(f.next() == 150);
  REQUIRE(f.missing_frames() == 0);
}

TEST_CASE("fetcher seek crossfades from the old position to the new one", "[engine]") {
  timeline::TimelineRing ring(Frames{4096}, 2);
  std::vector<float> data(2 * 3000);
  for (int i = 0; i < 3000; ++i) {
    const auto v = static_cast<float>(std::sin(i * 0.01));
    data[static_cast<std::size_t>(2 * i)] = data[static_cast<std::size_t>(2 * i + 1)] = v;
  }
  ring.write(data);
  TimelineFetcher f(ring, 240);
  f.start_at(0);
  std::vector<float> out(2 * 1000);
  f.fetch(std::span<float>(out).first(2 * 100));
  f.seek(700);  // jump a quarter cycle ahead
  f.fetch(std::span<float>(out).subspan(2 * 100));
  REQUIRE(f.next() == 1700);
  double worst = 0.0;
  for (std::size_t i = 1; i < 1000; ++i)
    worst = std::max(worst, std::abs(static_cast<double>(out[2 * i] - out[2 * i - 2])));
  // A cut would step by up to 2.0; the fade spreads it over 240 frames.
  REQUIRE(worst < 0.02);
  // After the fade the stream is exactly the new position.
  REQUIRE(out[2 * 500] == data[2 * (500 + 700)]);
}

TEST_CASE("fetcher counts frames that are not written yet", "[engine]") {
  timeline::TimelineRing ring(Frames{256}, 2);
  TimelineFetcher f(ring, 16);
  f.start_at(10);
  std::vector<float> out(2 * 20);
  f.fetch(out);
  REQUIRE(f.missing_frames() == 20);
}
