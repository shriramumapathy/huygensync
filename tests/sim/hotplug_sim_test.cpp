// Hot-plug. Engine side: an output that starts to play fades in, and one whose device has just been
// reported back is reopened at once instead of when its backoff runs out. API side: known outputs join by
// themselves with their saved settings, unknown ones are only announced (the P4 exit criteria).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>

#include "huysync/api/group_sync.hpp"

#include "support/api_harness.hpp"
#include "support/sim_rig.hpp"

using namespace huysync;
using namespace huysync::test;
using namespace std::chrono_literals;

namespace {

void sine_source(SimRig& rig) {
  FakeSourceConfig c;
  c.name = "sine";
  c.signal = FakeSourceConfig::Signal::kSine;
  c.frequency = 1000.0;
  c.amplitude = 0.5F;
  rig.engine().set_source(std::make_unique<FakeSource>(c, rig.clock()));
}

// The loudest sample `f` played in the `window` that ended at `until`.
double peak(const FakeOutput& f, TimePoint until, Duration window) {
  const auto frames = static_cast<std::size_t>(to_seconds(window) * f.true_rate());
  double worst = 0.0;
  for (float v : f.played_since(until - window, frames))
    worst = std::max(worst, static_cast<double>(std::abs(v)));
  return worst;
}

bool playing(engine::Engine& e, const char* id) {
  const auto o = e.output(DeviceId{id});
  return o && (o->state == engine::OutputState::kLocked || o->state == engine::OutputState::kDegraded);
}

// Runs until `id` starts to play; returns when that was.
TimePoint run_until_playing(SimRig& rig, const char* id, Duration limit) {
  TimePoint at{};
  rig.run_for(limit, [&] {
    if (at == TimePoint{} && playing(rig.engine(), id)) at = rig.clock().now();
  });
  REQUIRE(at != TimePoint{});
  return at;
}

}  // namespace

TEST_CASE("an output that joins fades in over the configured time", "[sim][hotplug]") {
  engine::EngineConfig cfg;
  cfg.fade_in = 300ms;
  SimRig rig(cfg);
  auto& first = rig.add(fake_config("a", 48000, 20, 60ms, 1));
  sine_source(rig);
  rig.start();
  rig.run_for(5s);
  REQUIRE(playing(rig.engine(), "a"));
  REQUIRE(peak(first, rig.clock().now() - 100ms, 50ms) > 0.45);

  auto& late = rig.add(fake_config("b", 44100, -50, 60ms, 2));
  const TimePoint t0 = run_until_playing(rig, "b", 4s);
  // What was written when it started to play sounds one downstream latency and one buffer later; the
  // level is read well inside each part of the fade.
  rig.run_for(2s - (rig.clock().now() - t0) + 1s);
  const TimePoint sounds = t0 + 60ms;
  const double early = peak(late, sounds + 80ms, 20ms);
  const double middle = peak(late, sounds + 200ms, 20ms);
  const double done = peak(late, sounds + 600ms, 50ms);
  INFO("early " << early << " middle " << middle << " done " << done);
  REQUIRE(early < 0.2);
  REQUIRE(middle > early);
  REQUIRE(middle < 0.45);
  REQUIRE(done > 0.45);
  // The one that was already playing never dipped.
  REQUIRE(peak(first, sounds + 300ms, 300ms) > 0.45);
  REQUIRE(first.xruns() == 0);
}

TEST_CASE("an output that comes back after a drop-out fades in again", "[sim][hotplug]") {
  engine::EngineConfig cfg;
  cfg.fade_in = 300ms;
  SimRig rig(cfg);
  rig.add(fake_config("a", 48000, 20, 60ms, 1));
  auto& victim = rig.add(fake_config("b", 48000, -30, 60ms, 2));
  sine_source(rig);
  rig.start();
  rig.run_for(6s);
  REQUIRE(playing(rig.engine(), "b"));
  victim.disconnect();
  victim.set_reconnect_at(rig.clock().now() + 1s);
  rig.run_for(500ms);
  REQUIRE_FALSE(playing(rig.engine(), "b"));
  const TimePoint t0 = run_until_playing(rig, "b", 6s);
  rig.run_for(1s);
  const TimePoint sounds = t0 + 60ms;
  const double early = peak(victim, sounds + 80ms, 20ms);
  const double done = peak(victim, sounds + 600ms, 50ms);
  INFO("early " << early << " done " << done);
  REQUIRE(early < 0.2);
  REQUIRE(done > 0.45);
}

TEST_CASE("retry_output reopens a lost output at once, not when its backoff runs out", "[sim][hotplug]") {
  // Two identical runs. The device is away long enough for the backoff to reach its 2 s maximum and
  // comes back just after an attempt has failed. Only the run that is told about it reopens promptly.
  auto run = [](bool tell) {
    SimRig rig;
    rig.add(fake_config("a", 48000, 20, 60ms, 1));
    auto& victim = rig.add(fake_config("b", 48000, -30, 60ms, 2));
    rig.ramp_source();
    rig.start();
    rig.run_for(6s);
    victim.disconnect();
    const TimePoint back = rig.clock().now() + 4s;
    victim.set_reconnect_at(back);
    rig.run_for(4s);
    REQUIRE_FALSE(victim.is_open());
    if (tell) REQUIRE(rig.engine().retry_output(DeviceId{"b"}).ok());
    rig.run_for(150ms);
    const bool open = victim.is_open();
    rig.run_for(6s);
    REQUIRE(victim.is_open());  // either way it comes back in the end
    return open;
  };
  REQUIRE(run(true));
  REQUIRE_FALSE(run(false));
}

TEST_CASE("retry_output leaves a playing output alone and rejects an unknown one", "[sim][hotplug]") {
  SimRig rig;
  auto& a = rig.add(fake_config("a", 48000, 20, 60ms, 1));
  rig.ramp_source();
  rig.start();
  rig.run_for(5s);
  const int opens = a.opens();
  REQUIRE(rig.engine().retry_output(DeviceId{"a"}).ok());
  rig.run_for(500ms);
  REQUIRE(a.opens() == opens);
  REQUIRE(a.xruns() == 0);
  REQUIRE(rig.engine().retry_output(DeviceId{"nope"}).error().code == ErrorCode::kNotFound);
}

TEST_CASE("when a slower output joins, the others follow the longer group latency together",
          "[sim][hotplug]") {
  SimRig rig;
  rig.add(fake_config("a", 48000, 10, 50ms, 1));
  rig.add(fake_config("b", 44100, -20, 90ms, 2));  // a jump made at the same moment is heard 40 ms apart
  rig.ramp_source();
  rig.start();
  rig.run_for(5s);
  const Duration before = rig.engine().status().group_latency;
  const std::vector<FakeOutput*> two = rig.fakes();
  auto slow = fake_config("c", 48000, 0, 130ms, 3);
  REQUIRE(rig.engine().add_output(std::make_unique<FakeOutput>(slow, rig.clock()), {130ms, {}}));
  REQUIRE(rig.engine().status().group_latency - before == 40ms);
  SkewStats stats;
  rig.run_for(3s, [&] { stats.add(SimRig::skew_ms(two, rig.clock().now() - 2ms)); });
  INFO("worst skew between the two while the group latency moved: " << stats.worst << " ms");
  REQUIRE(stats.samples > 2900);
  REQUIRE(stats.worst < 2.0);
  REQUIRE(rig.engine().output(DeviceId{"a"})->resyncs == 1);
  REQUIRE(rig.engine().output(DeviceId{"b"})->resyncs == 1);
}

// ---------------------------------------------------------------------------------------------------------
// Hot-plug through the API: providers report devices, known outputs join with their saved settings.

namespace {

// The harness's third speaker, as the provider reports it when it appears.
FakeOutputConfig spk2_config() {
  auto c = fake_config("spk2", 48000, 20.0, 130ms, 3);
  c.info.kind = device::DeviceKind::kBluetooth;
  c.info.reported_latency = 130ms;
  return c;
}

api::Json saved_member(const char* id, double gain) {
  return api::Json{{"id", id},
                   {"name", id},
                   {"gain", gain},
                   {"muted", false},
                   {"route", "stereo"},
                   {"trim_ms", 0.0},
                   {"eq", api::Json::array()}};
}

bool has_event(ApiHarness& h, const std::string& type, const std::function<bool(const api::Json&)>& match) {
  return std::any_of(h.events().begin(), h.events().end(), [&](const api::Json& e) {
    return e.value("method", "") == "event" && e["params"].value("type", "") == type && match(e["params"]);
  });
}

// Runs `d` while checking the outputs in `ids`; returns when `target` started to play, if it did.
struct Watch {
  SkewStats skew;
  std::optional<TimePoint> playing_at;
};
Watch watch(ApiHarness& h, Duration d, const std::vector<std::string>& ids, const char* target = nullptr) {
  Watch w;
  h.rig().run_for(d, [&] {
    h.server().run_pending();
    std::vector<FakeOutput*> fakes;
    for (const auto& id : ids) fakes.push_back(h.provider().last_created(DeviceId{id}));
    w.skew.add(SimRig::skew_ms(fakes, h.rig().clock().now() - 2ms));
    if (target && !w.playing_at && playing(h.engine(), target)) w.playing_at = h.rig().clock().now();
  });
  h.run(0ms);  // collect the events
  return w;
}

std::uint64_t xruns(ApiHarness& h, const char* id) { return h.engine().output(DeviceId{id})->xruns; }

}  // namespace

TEST_CASE("an output joins, drops out and rejoins while the others stay in sync and never underrun",
          "[sim][hotplug]") {
  ApiHarness h({}, [](ApiHarness& hh, api::Services&) {
    // Unity gain: the skew is measured by decoding the ramp each output plays, which a gain would scale.
    // That saved settings are applied is checked by the tests below.
    auto m = saved_member("spk2", 1.0);
    m["name"] = "Patio";
    hh.members().stored = api::Json::array({m});
    hh.provider().remove(DeviceId{"spk2"});  // known, but not here when the daemon starts
  });
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "ramp"}})) == "ok");
  REQUIRE(ApiHarness::error_kind(
              h.call("group.add", {{"id", "spk0"}, {"latency_ms", 50}, {"calibrate", false}})) == "ok");
  REQUIRE(ApiHarness::error_kind(
              h.call("group.add", {{"id", "spk1"}, {"latency_ms", 90}, {"calibrate", false}})) == "ok");
  h.run(5s);
  REQUIRE(playing(h.engine(), "spk0"));
  REQUIRE(playing(h.engine(), "spk1"));
  REQUIRE_FALSE(h.engine().output(DeviceId{"spk2"}));
  const auto x0 = xruns(h, "spk0");
  const auto x1 = xruns(h, "spk1");
  const std::vector<std::string> others{"spk0", "spk1"};

  // It appears: it joins by itself, with its saved settings, and plays within 3 s.
  h.events().clear();
  TimePoint appeared = h.rig().clock().now();
  h.provider().add(spk2_config());
  auto w = watch(h, 3s, others, "spk2");
  REQUIRE(w.playing_at);
  INFO("joined after " << to_ms(*w.playing_at - appeared) << " ms");
  REQUIRE(*w.playing_at - appeared <= 3s);
  REQUIRE(has_event(h, "device_changed", [](const api::Json& d) {
    // Known: it starts joining at once (its device is opened off the control thread, so the event goes
    // out while it is on its way in; it is playing within 3 s, checked above).
    return d["id"] == "spk2" && d["change"] == "added" && d["known"] == true && d["joining"] == true;
  }));
  REQUIRE(has_event(h, "group_changed", [](const api::Json& d) { return d.value("auto", false); }));
  REQUIRE(w.skew.worst <= api::kSkewTargetMs);

  // All three together, with the newcomer inside the target as well.
  auto all = watch(h, 4s, {"spk0", "spk1", "spk2"});
  REQUIRE(all.skew.samples > 3000);
  REQUIRE(all.skew.worst <= api::kSkewTargetMs);

  // It drops out: the others carry on undisturbed.
  FakeOutput* gone = h.provider().last_created(DeviceId{"spk2"});
  gone->disconnect();
  h.provider().remove(DeviceId{"spk2"});
  w = watch(h, 3s, others);
  REQUIRE(h.engine().output(DeviceId{"spk2"})->state == engine::OutputState::kLost);
  REQUIRE(w.skew.worst <= api::kSkewTargetMs);

  // It comes back: reopened at once, playing within 3 s.
  h.events().clear();
  appeared = h.rig().clock().now();
  gone->set_reconnect_at(appeared);
  h.provider().add(spk2_config());
  w = watch(h, 3s, others, "spk2");
  REQUIRE(w.playing_at);
  INFO("back after " << to_ms(*w.playing_at - appeared) << " ms");
  REQUIRE(*w.playing_at - appeared <= 3s);
  REQUIRE(w.skew.worst <= api::kSkewTargetMs);
  REQUIRE(xruns(h, "spk0") == x0);
  REQUIRE(xruns(h, "spk1") == x1);

  // What it joined with is saved, for the next time the daemon starts.
  h.run(2s);
  REQUIRE(h.members().saves > 0);
  REQUIRE(h.members().stored.size() == 3);
}

TEST_CASE("an unknown output that appears is only announced", "[sim][hotplug]") {
  ApiHarness h;
  REQUIRE(ApiHarness::error_kind(h.call("source.select", {{"kind", "tone"}})) == "ok");
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk0"}, {"calibrate", false}})) == "ok");
  h.run(1s);
  h.events().clear();
  auto c = fake_config("newcomer", 48000, 0.0, 60ms, 9);
  h.provider().add(c);
  h.run(3s);
  REQUIRE_FALSE(h.engine().output(DeviceId{"newcomer"}));
  REQUIRE(has_event(h, "device_changed", [](const api::Json& d) {
    return d["id"] == "newcomer" && d["change"] == "added" && d["known"] == false && d["in_group"] == false;
  }));
  REQUIRE_FALSE(has_event(h, "group_changed", [](const api::Json&) { return true; }));
  const auto list = h.call("device.list")["result"]["outputs"];
  REQUIRE(std::any_of(list.begin(), list.end(),
                      [](const api::Json& d) { return d["id"] == "newcomer" && d["known"] == false; }));
}

TEST_CASE("known outputs that are present join when the daemon starts, with their settings",
          "[sim][hotplug]") {
  ApiHarness h({}, [](ApiHarness& hh, api::Services&) {
    hh.members().stored = api::Json::array({saved_member("spk1", 0.25), saved_member("gone", 1.0)});
  });
  const auto o = h.engine().output(DeviceId{"spk1"});
  REQUIRE(o);
  REQUIRE(o->params.gain == 0.25F);
  const auto st = h.call("state.get")["result"];
  REQUIRE(st["group"]["members"] == api::Json::array({"spk1"}));
  REQUIRE(st["group"]["waiting"] == api::Json::array({"gone"}));
  REQUIRE(st["group"]["auto_join"] == true);
}

TEST_CASE("an output taken out on purpose does not come back by itself", "[sim][hotplug]") {
  ApiHarness h;
  REQUIRE(ApiHarness::error_kind(h.call("group.add", {{"id", "spk2"}, {"calibrate", false}})) == "ok");
  h.run(1s);
  REQUIRE(ApiHarness::error_kind(h.call("group.remove", {{"id", "spk2"}})) == "ok");
  h.provider().remove(DeviceId{"spk2"});
  h.provider().add(spk2_config());
  h.run(2s);
  REQUIRE_FALSE(h.engine().output(DeviceId{"spk2"}));
  REQUIRE(h.call("state.get")["result"]["group"]["waiting"].empty());
}

TEST_CASE("with automatic joining off, known outputs wait until it is switched on", "[sim][hotplug]") {
  ApiHarness h({}, [](ApiHarness& hh, api::Services&) {
    hh.members().stored = api::Json::array({saved_member("spk2", 0.5)});
    hh.provider().remove(DeviceId{"spk2"});
  });
  REQUIRE(h.call("group.configure", {{"auto_join", false}})["result"]["auto_join"] == false);
  h.provider().add(spk2_config());
  h.run(2s);
  REQUIRE_FALSE(h.engine().output(DeviceId{"spk2"}));
  REQUIRE(h.call("group.configure", {{"auto_join", true}})["result"]["auto_join"] == true);
  REQUIRE(h.engine().output(DeviceId{"spk2"}));
  REQUIRE(h.engine().output(DeviceId{"spk2"})->params.gain == 0.5F);
}

TEST_CASE("a loaded profile decides who joins: missing members join when they appear", "[sim][hotplug]") {
  ApiHarness h({}, [](ApiHarness& hh, api::Services&) { hh.provider().remove(DeviceId{"spk2"}); });
  h.profiles().profiles["Party"] =
      api::Json{{"name", "Party"},
                {"members", api::Json::array({saved_member("spk0", 0.8), saved_member("spk2", 0.4)})},
                {"volume", 1.0},
                {"latency_mode", "balanced"}};
  const auto r = h.call("group.load_profile", {{"name", "Party"}})["result"];
  REQUIRE(r["missing"] == api::Json::array({"spk2"}));
  h.provider().add(spk2_config());
  h.run(1s);
  REQUIRE(h.engine().output(DeviceId{"spk2"}));
  REQUIRE(h.engine().output(DeviceId{"spk2"})->params.gain == 0.4F);
}
