// SimRig: a deterministic engine on a FakeClock with FakeOutputs and a ramp source. Steps virtual time in
// 1 ms ticks and measures true skew by decoding which timeline position each fake is sounding.
#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "huysync/engine/engine.hpp"
#include "huysync/util/fake_clock.hpp"

#include "fake/fake_output.hpp"
#include "fake/fake_source.hpp"

namespace huysync::test {

using backends::fake::FakeOutput;
using backends::fake::FakeOutputConfig;
using backends::fake::FakeSource;
using backends::fake::FakeSourceConfig;

inline FakeOutputConfig fake_config(const std::string& id, double rate, double ppm, Duration latency,
                                    std::uint32_t seed = 1) {
  FakeOutputConfig c;
  c.info.id = DeviceId{id};
  c.info.name = id;
  c.native_rate = rate;
  c.ppm = ppm;
  c.downstream_latency = latency;
  c.seed = seed;
  return c;
}

class SimRig {
 public:
  explicit SimRig(engine::EngineConfig cfg = {}) {
    cfg.deterministic = true;
    if (cfg.quality == dsp::ResamplerQuality::kBalanced) cfg.quality = dsp::ResamplerQuality::kFast;
    engine_ = std::make_unique<engine::Engine>(cfg, clock_);
  }

  util::FakeClock& clock() { return clock_; }
  engine::Engine& engine() { return *engine_; }

  // Adds a fake; the engine is told the true downstream latency unless `estimate` says otherwise.
  FakeOutput& add(FakeOutputConfig c, std::optional<Duration> estimate = std::nullopt) {
    auto dev = std::make_unique<FakeOutput>(c, clock_);
    FakeOutput* raw = dev.get();
    engine::OutputSettings s;
    s.downstream_latency = estimate.value_or(c.downstream_latency);
    const auto st = engine_->add_output(std::move(dev), s);
    if (!st) throw std::runtime_error(st.error().describe());
    fakes_.push_back(raw);
    return *raw;
  }
  void forget(FakeOutput* f) { std::erase(fakes_, f); }

  void ramp_source(source::SourceClock clock = source::SourceClock::kPulled, double ppm = 0.0,
                   Duration burst = Duration{0}) {
    FakeSourceConfig c;
    c.name = "ramp";
    c.signal = FakeSourceConfig::Signal::kRamp;
    c.clock = clock;
    c.ppm = ppm;
    c.burst = burst;
    engine_->set_source(std::make_unique<FakeSource>(c, clock_));
  }

  void start() { engine_->start(); }

  // Another engine on the same clock, started and stepped with this one: a zone's. The rig keeps only a
  // weak reference, so whoever owns it may drop it.
  std::shared_ptr<engine::Engine> make_engine() {
    engine::EngineConfig cfg = engine_->config();
    auto e = std::make_shared<engine::Engine>(cfg, clock_);
    e->start();
    extra_.push_back(e);
    return e;
  }

  void run_for(Duration d, const std::function<void()>& each_ms = {}) {
    const auto steps = d / std::chrono::milliseconds(1);
    for (std::int64_t i = 0; i < steps; ++i) {
      clock_.advance(std::chrono::milliseconds(1));
      engine_->step();
      for (auto it = extra_.begin(); it != extra_.end();) {
        if (auto e = it->lock()) {
          e->step();
          ++it;
        } else {
          it = extra_.erase(it);
        }
      }
      if (each_ms) each_ms();
    }
  }

  // Timeline position (mod the ramp period) that `f` is sounding at true time t, if it is clean.
  static std::optional<double> position(const FakeOutput& f, TimePoint t) {
    const auto s = f.sounding(t);
    if (!s) return std::nullopt;
    const float v = (*s)[0];
    if (v < -0.499F || v > 0.499F) return std::nullopt;  // too close to the ramp's wrap
    return backends::fake::ramp_position(v);
  }

  // Largest pairwise difference, in ms, between the positions the given fakes sound at time t.
  static std::optional<double> skew_ms(const std::vector<FakeOutput*>& fakes, TimePoint t) {
    std::vector<double> pos;
    for (const auto* f : fakes) {
      const auto p = position(*f, t);
      if (!p) return std::nullopt;
      pos.push_back(*p);
    }
    if (pos.size() < 2) return 0.0;
    // Unwrap relative to the first.
    double lo = 0.0;
    double hi = 0.0;
    for (double p : pos) {
      double d = p - pos[0];
      d -= backends::fake::kRampPeriod * std::round(d / backends::fake::kRampPeriod);
      lo = std::min(lo, d);
      hi = std::max(hi, d);
    }
    return (hi - lo) / 48.0;
  }

  std::optional<double> skew_ms(TimePoint t) const { return skew_ms(fakes_, t); }
  std::optional<double> skew_now() const {
    return skew_ms(fakes_, clock_.now() - std::chrono::milliseconds(2));
  }
  const std::vector<FakeOutput*>& fakes() const { return fakes_; }

 private:
  util::FakeClock clock_;
  std::unique_ptr<engine::Engine> engine_;
  std::vector<FakeOutput*> fakes_;
  std::vector<std::weak_ptr<engine::Engine>> extra_;
};

// Tracks the worst skew over a window, counting samples that could not be measured.
struct SkewStats {
  double worst = 0.0;
  int samples = 0;
  int unmeasured = 0;
  void add(std::optional<double> s) {
    if (!s) {
      ++unmeasured;
      return;
    }
    worst = std::max(worst, *s);
    ++samples;
  }
};

}  // namespace huysync::test
