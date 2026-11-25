#include <catch2/catch_test_macros.hpp>

#include "support/sim_rig.hpp"

using namespace huysync;
using namespace huysync::test;
using namespace std::chrono_literals;

TEST_CASE("engine rejects invalid control input", "[engine]") {
  SimRig rig;
  rig.add(fake_config("a", 48000, 0, 100ms));
  auto& e = rig.engine();
  REQUIRE(e.remove_output(DeviceId{"nope"}).error().code == ErrorCode::kNotFound);
  dsp::ChainParams p;
  p.gain = 5.0F;
  REQUIRE(e.set_params(DeviceId{"a"}, p).error().code == ErrorCode::kOutOfRange);
  p.gain = 1.0F;
  p.eq.bands[0] = dsp::EqBand{true, dsp::BandType::kPeaking, 5.0F, 1.0F, 0.0F};
  REQUIRE(e.set_params(DeviceId{"a"}, p).error().code == ErrorCode::kOutOfRange);
  REQUIRE(e.set_master_gain(-1.0F).error().code == ErrorCode::kOutOfRange);
  REQUIRE(e.set_downstream_latency(DeviceId{"a"}, 3s).error().code == ErrorCode::kOutOfRange);
  REQUIRE(e.set_latency_mode(sync::LatencyMode::kCustom, 50ms).error().code == ErrorCode::kOutOfRange);
  engine::OutputSettings bad;
  bad.downstream_latency = -1ms;
  REQUIRE(e.add_output(std::make_unique<FakeOutput>(fake_config("b", 48000, 0, 0ms), rig.clock()), bad)
              .error()
              .code == ErrorCode::kOutOfRange);
}

TEST_CASE("group latency follows the slowest output and the mode", "[engine]") {
  SimRig rig;
  rig.add(fake_config("a", 48000, 0, 100ms));
  auto& e = rig.engine();
  const auto g1 = e.status().group_latency;
  REQUIRE(e.set_downstream_latency(DeviceId{"a"}, 300ms).ok());
  REQUIRE(e.status().group_latency - g1 == 200ms);
  REQUIRE(e.set_latency_mode(sync::LatencyMode::kSafe).ok());
  REQUIRE(e.status().group_latency > g1 + 200ms);
  REQUIRE(e.set_latency_mode(sync::LatencyMode::kCustom, 900ms).ok());
  REQUIRE(e.status().group_latency == 900ms);
}

TEST_CASE("outputs report state, rate and parameters", "[engine]") {
  SimRig rig;
  rig.add(fake_config("a", 44100, 0, 100ms));
  rig.ramp_source();
  rig.start();
  rig.run_for(3s);
  const auto o = rig.engine().output(DeviceId{"a"});
  REQUIRE(o.has_value());
  REQUIRE(o->state == engine::OutputState::kLocked);
  REQUIRE(o->device_rate == SampleRate{44100});
  REQUIRE(o->queued_ms > 20.0);
  REQUIRE(o->dll_locked);
  dsp::ChainParams p;
  p.gain = 0.5F;
  p.mix = dsp::mix_preset(dsp::RouteMode::kMono);
  REQUIRE(rig.engine().set_params(DeviceId{"a"}, p).ok());
  REQUIRE(rig.engine().set_master_gain(0.8F).ok());
  const auto o2 = rig.engine().output(DeviceId{"a"});
  REQUIRE(o2->params.gain == 0.5F);
  REQUIRE(o2->params.master_gain == 0.8F);
  REQUIRE(dsp::route_of(o2->params.mix) == dsp::RouteMode::kMono);
  REQUIRE(rig.engine().status().source_name == "ramp");
  REQUIRE(to_string(engine::OutputState::kDegraded) == "degraded");
}

TEST_CASE("gain change reaches the device without a click", "[engine]") {
  SimRig rig;
  auto& f = rig.add(fake_config("a", 48000, 0, 0ms));
  backends::fake::FakeSourceConfig sc;
  sc.signal = backends::fake::FakeSourceConfig::Signal::kSine;
  sc.frequency = 200.0;
  sc.amplitude = 0.4F;
  rig.engine().set_source(std::make_unique<FakeSource>(sc, rig.clock()));
  rig.start();
  rig.run_for(3s);
  dsp::ChainParams p;
  p.gain = 2.0F;
  const TimePoint at = rig.clock().now();
  REQUIRE(rig.engine().set_params(DeviceId{"a"}, p).ok());
  rig.run_for(1s);
  const auto played = f.played_since(at - 100ms, 48000 / 2);
  double worst = 0.0;
  for (std::size_t i = 1; i < played.size(); ++i)
    worst = std::max(worst, std::abs(static_cast<double>(played[i] - played[i - 1])));
  // 200 Hz at 0.8 peak moves at most 2*pi*200/48000*0.8 = 0.021 per sample.
  REQUIRE(worst < 0.0215);
  float peak = 0.0F;
  for (std::size_t i = played.size() / 2; i < played.size(); ++i) peak = std::max(peak, std::abs(played[i]));
  REQUIRE(std::abs(peak - 0.8F) < 0.01F);
}

TEST_CASE("close_outputs closes every device and keeps the outputs listed", "[engine]") {
  // The daemon gives the outputs back only after this: a codec refuses some mixer changes while a stream
  // is open on it (seen on real hardware, 2026-11-24).
  SimRig rig;
  auto ca = fake_config("a", 48000, 0, 100ms);
  ca.probe = std::make_shared<backends::fake::FakeOutputProbe>();
  auto cb = fake_config("b", 48000, 0, 100ms);
  cb.probe = std::make_shared<backends::fake::FakeOutputProbe>();
  const auto pa = ca.probe, pb = cb.probe;
  rig.add(ca);
  rig.add(cb);
  rig.run_for(200ms);
  REQUIRE_FALSE(pa->closed.load());
  auto& e = rig.engine();
  e.stop();
  e.close_outputs();
  REQUIRE(pa->closed.load());
  REQUIRE(pb->closed.load());
  REQUIRE(e.outputs().size() == 2);
  e.close_outputs();  // idempotent
  REQUIRE(pa->calls_after_close.load() == 0);
}

TEST_CASE("an output prepared but never handed over closes its device", "[engine]") {
  SimRig rig;
  auto& e = rig.engine();
  auto probe = std::make_shared<backends::fake::FakeOutputProbe>();
  auto c = fake_config("p", 48000, 0, 20ms);
  c.probe = probe;
  {
    auto prepared = e.prepare_output(std::make_unique<FakeOutput>(c, rig.clock()), {});
    REQUIRE(prepared.ok());
    REQUIRE(prepared.value().id() == DeviceId{"p"});
    REQUIRE(prepared.value().open().ok());
    REQUIRE_FALSE(probe->closed.load());
  }
  REQUIRE(probe->closed.load());
  REQUIRE(probe->destroyed.load());
  REQUIRE(e.outputs().empty());
}

TEST_CASE("an output is handed over only once it is open, and only once", "[engine]") {
  SimRig rig;
  auto& e = rig.engine();
  auto unopened =
      e.prepare_output(std::make_unique<FakeOutput>(fake_config("q", 48000, 0, 20ms), rig.clock()), {});
  REQUIRE(unopened.ok());
  REQUIRE(e.commit_output(std::move(unopened).value()).error().code == ErrorCode::kInvalidArgument);
  auto first =
      e.prepare_output(std::make_unique<FakeOutput>(fake_config("q", 48000, 0, 20ms), rig.clock()), {});
  auto second =
      e.prepare_output(std::make_unique<FakeOutput>(fake_config("q", 48000, 0, 20ms), rig.clock()), {});
  REQUIRE(first.ok());
  REQUIRE(second.ok());
  REQUIRE(first.value().open().ok());
  REQUIRE(second.value().open().ok());
  REQUIRE(e.commit_output(std::move(first).value()).ok());
  REQUIRE(e.commit_output(std::move(second).value()).error().code == ErrorCode::kAlreadyExists);
  REQUIRE(e.outputs().size() == 1);
}
