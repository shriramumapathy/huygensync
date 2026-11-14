// The promise of state.get: a client that starts from a snapshot and applies the "state" events it is sent
// always holds what a fresh state.get would return.
#include <catch2/catch_test_macros.hpp>

#include <set>

#include "huysync/api/schema.hpp"
#include "huysync/api/state.hpp"
#include "huysync/ownership/ownership_coordinator.hpp"

#include "fake/fake_takeover.hpp"
#include "fake/memory_store.hpp"
#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
using namespace std::chrono_literals;

namespace {

// A frontend, reduced to what it must do with the protocol.
class Mirror {
 public:
  explicit Mirror(ApiHarness& h) : h_(h) {
    state_ = h_.call("state.get")["result"];
    revision_ = state_["revision"].get<std::uint64_t>();
    state_.erase("revision");
    h_.events().clear();  // whatever came before the snapshot is in the snapshot
  }

  // Applies the events received so far. Returns how many "state" events there were.
  int follow() {
    int applied = 0;
    for (const auto& e : h_.events()) {
      if (e.value("method", "") != "event") continue;
      const Json& p = e["params"];
      types_.insert(p["type"].get<std::string>());
      if (p["type"] != "state") continue;
      const auto rev = p["revision"].get<std::uint64_t>();
      if (rev <= revision_) continue;
      REQUIRE(rev == revision_ + 1);  // none lost, none out of order
      api::apply_state_patch(state_, p["patch"]);
      revision_ = rev;
      ++applied;
    }
    h_.events().clear();
    return applied;
  }

  // The mirror against the daemon's own answer.
  void check() {
    Json fresh = h_.call("state.get")["result"];
    follow();
    REQUIRE(fresh["revision"].get<std::uint64_t>() == revision_);
    fresh.erase("revision");
    REQUIRE(state_ == fresh);
  }

  [[nodiscard]] const Json& state() const { return state_; }
  [[nodiscard]] const std::set<std::string>& types() const { return types_; }

 private:
  ApiHarness& h_;
  Json state_;
  std::uint64_t revision_ = 0;
  std::set<std::string> types_;
};

bool has_null(const Json& j) {
  if (j.is_null()) return true;
  if (j.is_structured()) {
    for (const auto& v : j) {
      if (has_null(v)) return true;
    }
  }
  return false;
}

}  // namespace

TEST_CASE("a client that applies state events always equals a fresh state.get", "[sim][api][state]") {
  backends::fake::MemoryStore store;
  backends::fake::FakeTakeoverPlatform platform;
  ownership::OwnershipCoordinator owner(platform, store);
  api::Services extra;
  extra.ownership = &owner;
  ApiHarness h(extra);
  Mirror m(h);
  REQUIRE(m.state()["group"]["members"].empty());
  REQUIRE(m.state()["ownership"]["state"] == "released");

  const Json eq = Json::array({{{"type", "peaking"}, {"frequency_hz", 1000.0}, {"q", 1.0}, {"gain_db", -3.0}},
                               {{"type", "high_pass"}, {"frequency_hz", 80.0}, {"q", 0.7}}});
  const std::vector<std::pair<std::string, Json>> session{
      {"ownership.takeover", Json::object()},
      {"group.add", {{"id", "spk0"}, {"calibrate", false}}},
      {"group.add", {{"id", "spk1"}, {"calibrate", false}, {"latency_ms", 120.0}}},
      {"source.select", {{"kind", "tone"}}},
      {"output.set_gain", {{"id", "spk0"}, {"gain", 0.5}}},
      {"output.mute", {{"id", "spk1"}, {"muted", true}}},
      {"output.set_route", {{"id", "spk0"}, {"route", "left"}}},
      {"output.set_eq", {{"id", "spk1"}, {"bands", eq}}},
      {"output.set_trim", {{"id", "spk0"}, {"trim_ms", 12.5}}},
      {"output.set_latency", {{"id", "spk0"}, {"latency_ms", 180.0}}},
      {"group.set_volume", {{"gain", 0.8}}},
      {"engine.set_latency_mode", {{"mode", "safe"}}},
      {"engine.set_resampler_quality", {{"quality", "best"}}},
      {"group.configure", {{"kind", "earphones"}, {"auto_calibrate", false}}},
      {"output.set_eq", {{"id", "spk1"}, {"bands", Json::array()}}},
      {"group.save_profile", {{"name", "evening"}}},
      {"group.remove", {{"id", "spk0"}}},
      {"source.select", {{"kind", "ramp"}}},
      {"group.load_profile", {{"name", "evening"}}},
      {"group.add", {{"id", "spk2"}, {"calibrate", false}}},
      {"ownership.release", Json::object()},
  };
  for (const auto& [method, params] : session) {
    INFO(method);
    REQUIRE(ApiHarness::error_kind(h.call(method, params)) == "ok");
    h.server().run_pending();  // jobs, and what they post back
    h.run(300ms);              // outputs start, lock, change state
    m.check();
    REQUIRE_FALSE(has_null(m.state()));  // null would mean "remove" in a patch
  }

  // What the session did is what the mirror shows.
  REQUIRE(m.state()["group"]["members"].empty());  // the release emptied the group
  REQUIRE(m.state()["group"]["kind"] == "earphones");
  REQUIRE(m.state()["engine"]["latency_mode"] == "safe");
  REQUIRE(m.state()["engine"]["resampler_quality"] == "best");
  REQUIRE(m.state()["source"]["kind"] == "ramp");
  REQUIRE(m.state()["ownership"]["state"] == "released");

  // Every event type the daemon sent is one the schema lists.
  std::set<std::string> known;
  for (const auto& e : api::event_catalogue()) known.insert(e.type);
  REQUIRE(m.types().contains("state"));
  for (const auto& t : m.types()) {
    INFO(t);
    REQUIRE(known.contains(t));
  }
}

TEST_CASE("state events carry only what changed, and nothing when nothing did", "[sim][api][state]") {
  ApiHarness h;
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"calibrate", false}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk1"}, {"calibrate", false}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  h.run(5s);  // locked and settled
  Mirror m(h);

  // Playing for a minute moves the telemetry numbers, not the state.
  h.run(60s);
  REQUIRE(m.follow() == 0);

  // One change, one event, and only that member in it.
  REQUIRE(ApiHarness::error_kind(h.call("output.set_gain", {{"id", "spk1"}, {"gain", 0.25}})) == "ok");
  Json patch;
  int events = 0;
  for (const auto& e : h.events()) {
    if (e.value("method", "") == "event" && e["params"]["type"] == "state") {
      patch = e["params"]["patch"];
      ++events;
    }
  }
  REQUIRE(events == 1);
  REQUIRE(patch == Json{{"outputs", {{"spk1", {{"gain", 0.25}}}}}});
  REQUIRE(m.follow() == 1);
  REQUIRE(m.state()["outputs"]["spk1"]["gain"] == 0.25);

  // Setting the same value again is not a change; a rejected request is not one either.
  REQUIRE(ApiHarness::error_kind(h.call("output.set_gain", {{"id", "spk1"}, {"gain", 0.25}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("output.set_gain", {{"id", "spk1"}, {"gain", 99.0}})) ==
          "out_of_range");
  REQUIRE(m.follow() == 0);

  // An output that leaves is removed from the mirror, not left behind as a null.
  REQUIRE(ApiHarness::error_kind(h.call("group.remove", {{"id", "spk0"}})) == "ok");
  m.check();
  REQUIRE_FALSE(m.state()["outputs"].contains("spk0"));
  REQUIRE(m.state()["group"]["members"] == Json::array({"spk1"}));
}

TEST_CASE("state_diff and apply_state_patch are inverse on states without null", "[api][state]") {
  const Json a{{"x", 1}, {"o", {{"k", "v"}, {"gone", true}, {"deep", {{"n", 1}}}}}, {"list", {1, 2, 3}}};
  const Json b{{"x", 2},
               {"o", {{"k", "v"}, {"deep", {{"n", 1}, {"m", 2}}}}},
               {"list", {1, 2}},
               {"new", Json::object()}};
  const Json patch = api::state_diff(a, b);
  REQUIRE(patch == Json{{"x", 2},
                        {"o", {{"gone", nullptr}, {"deep", {{"m", 2}}}}},
                        {"list", {1, 2}},
                        {"new", Json::object()}});
  Json c = a;
  api::apply_state_patch(c, patch);
  REQUIRE(c == b);
  REQUIRE(api::state_diff(b, b) == Json::object());
  // A member that changes kind is replaced whole.
  Json d{{"o", 5}};
  api::apply_state_patch(d, api::state_diff(d, Json{{"o", {{"k", 1}}}}));
  REQUIRE(d == Json{{"o", {{"k", 1}}}});
}
