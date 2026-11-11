#include "huysync/util/result.hpp"

#include <catch2/catch_test_macros.hpp>

#include "huysync/util/types.hpp"

using namespace huysync;

namespace {
Result<int> parse_positive(int v) {
  if (v <= 0) return Error{ErrorCode::kOutOfRange, "must be positive"};
  return v;
}
}  // namespace

TEST_CASE("Result carries a value or a typed error", "[util]") {
  auto good = parse_positive(3);
  REQUIRE(good.ok());
  REQUIRE(*good == 3);
  auto bad = parse_positive(-1);
  REQUIRE_FALSE(bad.ok());
  REQUIRE(bad.error().code == ErrorCode::kOutOfRange);
  REQUIRE(bad.error().describe() == "out_of_range: must be positive");
  REQUIRE(bad.value_or(7) == 7);
}

TEST_CASE("Status defaults to ok and carries errors", "[util]") {
  Status s;
  REQUIRE(s.ok());
  Status e = Error{ErrorCode::kTimeout};
  REQUIRE_FALSE(e.ok());
  REQUIRE(e.error().describe() == "timeout");
}

TEST_CASE("strong types only allow meaningful arithmetic", "[util]") {
  const TimelinePos a{100};
  const TimelinePos b = a + Frames{50};
  REQUIRE((b - a) == Frames{50});
  REQUIRE(b.value() == 150);
  REQUIRE(frames_to_duration(Frames{48000}, kInternalRate) == std::chrono::seconds(1));
  REQUIRE(duration_to_frames(std::chrono::milliseconds(10), kInternalRate) == Frames{480});
  REQUIRE(Gain::from_linear_clamped(10.0F).linear() == Gain::kMaxLinear);
  REQUIRE(Gain::from_linear_clamped(-1.0F).linear() == 0.0F);
  REQUIRE_FALSE(Gain::is_valid_linear(4.5F));
  REQUIRE(DeviceId{"a"} < DeviceId{"b"});
}
