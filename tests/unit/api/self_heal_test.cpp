#include "huysync/api/self_heal.hpp"

#include <catch2/catch_test_macros.hpp>

#include <vector>

using namespace huysync;
using namespace std::chrono_literals;
using api::Json;

namespace {
TimePoint at(Duration d) { return TimePoint{d}; }
const std::vector<DeviceId> kMembers{DeviceId{"a"}, DeviceId{"b"}};
}  // namespace

TEST_CASE("a trigger is checked after the speaker settles, one at a time", "[api][heal]") {
  api::SelfHeal h;
  REQUIRE_FALSE(h.due(at(0s), kMembers));
  h.trigger(DeviceId{"b"}, api::HealTrigger::kCodec, at(5s));
  REQUIRE_FALSE(h.due(at(24s), kMembers));
  const auto d = h.due(at(25s), kMembers);
  REQUIRE(d);
  REQUIRE(d->id.str() == "b");
  REQUIRE(d->reason == "codec changed");
  h.started(d->id, at(25s));
  h.trigger(DeviceId{"a"}, api::HealTrigger::kReconnect, at(25s));
  REQUIRE_FALSE(h.due(at(50s), kMembers));  // b is still being checked
  h.finished();
  REQUIRE(h.due(at(50s), kMembers)->id.str() == "a");
}

TEST_CASE("a speaker checked a moment ago waits; every speaker is checked every twenty minutes",
          "[api][heal]") {
  api::SelfHeal h;
  REQUIRE_FALSE(h.due(at(0s), kMembers));  // both seen now
  h.started(DeviceId{"a"}, at(60s));
  h.finished();
  h.trigger(DeviceId{"a"}, api::HealTrigger::kUnderruns, at(60s));
  REQUIRE_FALSE(h.due(at(100s), kMembers));  // two minutes since its last check have not passed
  REQUIRE(h.due(at(180s), kMembers)->id.str() == "a");
  h.started(DeviceId{"a"}, at(180s));
  h.finished();
  REQUIRE_FALSE(h.due(at(1199s), kMembers));
  const auto rr = h.due(at(1200s), kMembers);
  REQUIRE(rr);
  REQUIRE(rr->id.str() == "b");  // the oldest
  REQUIRE(rr->reason == "round robin");
}

TEST_CASE("a check corrects only when it is trusted, and only a little at a time", "[api][heal]") {
  const api::SelfHeal h;
  const Json good{
      {"ok", true}, {"valid_repeats", 2}, {"spread_ms", 0.3}, {"peak_to_floor_db", 26.0}, {"error_ms", 1.2}};
  REQUIRE(h.judge(good).correct_ms == 1.2);
  Json big = good;
  big["error_ms"] = -9.0;
  REQUIRE(h.judge(big).correct_ms == -2.0);  // capped: closed over several checks
  Json small = good;
  small["error_ms"] = 0.2;
  REQUIRE_FALSE(h.judge(small).correct_ms);
  for (const auto& [k, v] : std::vector<std::pair<const char*, Json>>{
           {"ok", false}, {"valid_repeats", 1}, {"spread_ms", 1.5}, {"peak_to_floor_db", 14.0}}) {
    Json bad = good;
    bad[k] = v;
    INFO(k);
    REQUIRE_FALSE(h.judge(bad).correct_ms);
  }
}
