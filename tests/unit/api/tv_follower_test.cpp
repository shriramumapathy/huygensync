#include "tv_follower.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>

using namespace huysync;
using namespace std::chrono_literals;
using api::TvFollower;
using api::TvPosition;

namespace {
TimePoint at(double s) {
  return TimePoint{std::chrono::duration_cast<Duration>(std::chrono::duration<double>(s))};
}
}  // namespace

TEST_CASE("whole-second reports place a TV's clock by the moment the second ticks over", "[api][watch]") {
  // The TV is at media time 10.37 at t = 0 and runs at real time; it reports floor(media), polled every
  // 0.1 s. After the first tick-over the estimate is within half a poll.
  TvFollower f;
  for (int i = 0; i < 30; ++i) {
    const double t = 0.1 * i;
    f.report(TvPosition{true, std::floor(10.37 + t), 1.0, at(t)});
  }
  const auto m = f.tv_media_at(at(3.0), 0.0);
  REQUIRE(m.has_value());
  REQUIRE(std::abs(*m - 13.37) < 0.06);
  // A picture delay moves where the picture is seen.
  REQUIRE(std::abs(*f.tv_media_at(at(3.0), 0.25) - 13.12) < 0.06);
}

TEST_CASE("the follower asks for a re-seek only when off twice, and not too often", "[api][watch]") {
  TvFollower f(TvFollower::Config{0.12, 5s});
  f.report(TvPosition{true, 100.0, 0.0, at(0)});
  // In step: nothing.
  REQUIRE_FALSE(f.correction(at(1), 101.0, 0.0, 200ms));
  // Off by 0.3 s once: not yet; twice: re-seek to where the TV will be when the sound is heard.
  REQUIRE_FALSE(f.correction(at(2), 101.7, 0.0, 200ms));
  const auto to = f.correction(at(2.5), 102.2, 0.0, 200ms);
  REQUIRE(to.has_value());
  REQUIRE(std::abs(*to - 102.7) < 1e-6);
  // Off again at once: within 5 s of the last re-seek, it waits.
  REQUIRE_FALSE(f.correction(at(3), 102.0, 0.0, 200ms));
  REQUIRE_FALSE(f.correction(at(4), 103.0 - 0.5, 0.0, 200ms));
  // Paused: the TV's clock is unknown again.
  f.report(TvPosition{false, 110.0, 0.0, at(6)});
  REQUIRE_FALSE(f.tv_media_at(at(6), 0.0).has_value());
}
