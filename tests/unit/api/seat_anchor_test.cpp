#include "huysync/api/seat_anchor.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using api::Json;

namespace {
Json report() {
  // Measured from a phone 40 ms late: every figure carries it.
  return Json{{"devices", Json::array({
                              Json{{"id", "a"},
                                   {"ok", true},
                                   {"latency_before_ms", 100.0},
                                   {"measured_ms", 90.0},
                                   {"error_ms", -10.0}},
                              Json{{"id", "b"},
                                   {"ok", true},
                                   {"latency_before_ms", 100.0},
                                   {"measured_ms", 180.0},
                                   {"error_ms", 80.0}},
                              Json{{"id", "c"},
                                   {"ok", true},
                                   {"latency_before_ms", 130.0},
                                   {"measured_ms", 170.0},
                                   {"error_ms", 40.0}},
                              Json{{"id", "d"}, {"ok", false}, {"latency_before_ms", 100.0}},
                          })}};
}
}  // namespace

TEST_CASE("a seat measurement is anchored to the best-known output", "[api][seat]") {
  const auto r = api::anchor_seat(report(), [](const DeviceId& id) -> std::optional<double> {
    if (id.str() == "c") return 2.5;  // measured with this computer's microphone
    if (id.str() == "a") return 1.5;  // its own delay report
    return std::nullopt;
  });
  REQUIRE(r["anchored"] == true);
  REQUIRE(r["anchor"] == "c");
  REQUIRE(r["shift_ms"] == -40.0);
  REQUIRE(r["devices"][0]["measured_ms"] == 50.0);
  REQUIRE(r["devices"][1]["measured_ms"] == 140.0);
  REQUIRE(r["devices"][2]["measured_ms"] == 130.0);
  REQUIRE(r["devices"][1]["error_ms"] == 40.0);
  REQUIRE_FALSE(r["devices"][3].contains("measured_ms"));
}

TEST_CASE("with nothing known, the average is kept", "[api][seat]") {
  const auto r =
      api::anchor_seat(report(), [](const DeviceId&) -> std::optional<double> { return std::nullopt; });
  REQUIRE(r["anchored"] == false);
  REQUIRE_FALSE(r.contains("anchor"));
  const double mean =
      (r["devices"][0]["measured_ms"].get<double>() + r["devices"][1]["measured_ms"].get<double>() +
       r["devices"][2]["measured_ms"].get<double>()) /
      3.0;
  REQUIRE(std::abs(mean - 110.0) < 1e-9);
  REQUIRE(r["devices"][1]["measured_ms"].get<double>() - r["devices"][0]["measured_ms"].get<double>() ==
          90.0);
}
