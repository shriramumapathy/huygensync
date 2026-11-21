// A guest phone as a speaker (P21), simulated: the browser's clock runs fast or slow, blocks arrive late by
// a varying network delay, and its reports of what it played carry its clock-sync error. It must play in
// time with an ordinary output, to within the group's skew target.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <deque>
#include <map>
#include <random>

#include "huysync/api/group_sync.hpp"

#include "support/sim_rig.hpp"
#include "webaudio/webaudio.hpp"

using namespace huysync;
using namespace huysync::test;
using namespace std::chrono_literals;
namespace wa = huysync::backends::webaudio;

namespace {

struct Net {
  Duration delay = 20ms;   // one way, on average
  Duration jitter = 15ms;  // up to this much more, at random
};

// What a phone's browser does: holds what arrives, starts kLead after the first block, plays at its own
// clock's rate, reports every 250 ms what it has played and when (on the computer's clock, as its pings
// estimated it).
class SimBrowser {
 public:
  SimBrowser(wa::StreamPeer& peer, util::FakeClock& clock, double ppm, Net net, Duration sync_error,
             double latency_s)
      : peer_(peer),
        clock_(clock),
        rate_(wa::kRate * (1.0 + ppm * 1e-6)),
        net_(net),
        sync_error_(sync_error),
        latency_s_(latency_s),
        rng_(7) {}

  void step() {
    const TimePoint now = clock_.now();
    std::string block;
    while (peer_.next_block(block)) {
      std::uniform_real_distribution<double> u(0.0, 1.0);
      const auto arrive = now + net_.delay + std::chrono::duration_cast<Duration>(net_.jitter * u(rng_));
      in_flight_.push_back({std::max(arrive, last_arrival_), block});  // TCP keeps the order
      last_arrival_ = in_flight_.back().first;
    }
    while (!in_flight_.empty() && in_flight_.front().first <= now) {
      receive(in_flight_.front().second, in_flight_.front().first);
      in_flight_.pop_front();
    }
    if (started_ && now >= next_report_) {
      next_report_ = now + 250ms;
      const double played = std::floor(std::max(0.0, to_seconds(now - anchor_)) * rate_);
      const auto at = now + sync_error_;  // where the browser believes "now" is on our clock
      peer_.on_text(R"({"t":"report","gen":)" + std::to_string(gen_) + R"(,"played":)" +
                        std::to_string(static_cast<std::int64_t>(played)) + R"(,"at":)" +
                        std::to_string(at.time_since_epoch().count()) + R"(,"lat":)" +
                        std::to_string(latency_s_) + R"(,"under":)" + std::to_string(underruns_) + "}",
                    reply_);
    }
  }

  // The timeline position the phone's speaker sounds at time t, read back from the ramp.
  [[nodiscard]] std::optional<double> position(TimePoint t) const {
    if (!started_) return std::nullopt;
    const double idx = to_seconds(t - anchor_) * rate_ - latency_s_ * rate_;
    if (idx < 0) return std::nullopt;
    const auto it = samples_.find(static_cast<std::int64_t>(idx));
    if (it == samples_.end()) return std::nullopt;
    if (it->second < -0.499F || it->second > 0.499F) return std::nullopt;
    return backends::fake::ramp_position(it->second);
  }
  [[nodiscard]] std::uint64_t underruns() const { return underruns_; }

 private:
  void receive(const std::string& b, TimePoint at) {
    REQUIRE(b.compare(0, 4, "HSPK") == 0);
    const auto gen = static_cast<std::uint32_t>(static_cast<unsigned char>(b[6]) |
                                                (static_cast<unsigned char>(b[7]) << 8));
    std::uint64_t first = 0;
    for (std::size_t i = 0; i < 8; ++i)
      first |= static_cast<std::uint64_t>(static_cast<unsigned char>(b[8 + i])) << (8 * i);
    if (!started_ || gen != gen_) {
      gen_ = gen;
      started_ = true;
      anchor_ = at + wa::kLead;  // frame 0 of this generation sounds a jitter buffer after it arrived
      samples_.clear();
    }
    const std::size_t frames = (b.size() - wa::kHeaderBytes) / 4;
    const double due = to_seconds(anchor_ - at) + static_cast<double>(first) / rate_;
    if (due < 0) ++underruns_;  // it came after its time: a real browser would skip it
    for (std::size_t i = 0; i < frames; ++i) {
      const auto lo = static_cast<unsigned char>(b[wa::kHeaderBytes + 4 * i]);
      const auto hi = static_cast<unsigned char>(b[wa::kHeaderBytes + 4 * i + 1]);
      const auto s = static_cast<std::int16_t>(static_cast<std::uint16_t>(lo | (hi << 8)));
      samples_[static_cast<std::int64_t>(first + i)] = static_cast<float>(s) / 32767.0F;
    }
  }

  wa::StreamPeer& peer_;
  util::FakeClock& clock_;
  double rate_;
  Net net_;
  Duration sync_error_;
  double latency_s_;
  std::mt19937 rng_;
  std::deque<std::pair<TimePoint, std::string>> in_flight_;
  TimePoint last_arrival_{};
  bool started_ = false;
  std::uint32_t gen_ = 0;
  TimePoint anchor_{};
  TimePoint next_report_{};
  std::map<std::int64_t, float> samples_;
  std::uint64_t underruns_ = 0;
  std::string reply_;
};

std::optional<double> skew_ms(std::optional<double> a, std::optional<double> b) {
  if (!a || !b) return std::nullopt;
  double d = *b - *a;
  d -= backends::fake::kRampPeriod * std::round(d / backends::fake::kRampPeriod);
  return std::abs(d) / wa::kRate * 1000.0;
}

double run(double ppm, Net net, Duration sync_error, double latency_s, std::uint64_t* underruns = nullptr) {
  SimRig rig;
  rig.ramp_source();
  auto& wired = rig.add(fake_config("wired", 48000, 0.0, 30ms));
  wa::GuestSpeakers guests(rig.clock());
  auto peer = guests.attach("abcd1234", "Anna");
  REQUIRE(peer);
  SimBrowser browser(*peer, rig.clock(), ppm, net, sync_error, latency_s);
  auto dev = guests.create(DeviceId{wa::GuestSpeakers::device_id("abcd1234")});
  REQUIRE(dev);
  // The browser reports its output latency in its timing; nothing else is known about the phone, as in the
  // daemon before a measurement.
  engine::OutputSettings s;
  s.downstream_latency = Duration{0};
  REQUIRE(rig.engine().add_output(std::move(dev), s).ok());
  rig.start();
  rig.run_for(20s, [&] { browser.step(); });  // settle
  double worst = 0.0;
  int measured = 0;
  rig.run_for(20s, [&] {
    browser.step();
    const TimePoint t = rig.clock().now() - 2ms;
    if (t.time_since_epoch() % 50ms != 0ms) return;
    if (const auto k = skew_ms(SimRig::position(wired, t), browser.position(t))) {
      worst = std::max(worst, *k);
      ++measured;
    }
  });
  REQUIRE(measured > 300);
  if (underruns) *underruns = browser.underruns();
  return worst;
}

}  // namespace

TEST_CASE("guest_speaker_01_a_phone_plays_in_time_with_a_wired_output", "[sim][guest]") {
  std::uint64_t under = 0;
  const double worst = run(80.0, Net{}, 0ms, 0.02, &under);
  INFO("worst skew " << worst << " ms");
  REQUIRE(worst < api::kSkewTargetMs);
  REQUIRE(under == 0);
}

TEST_CASE("guest_speaker_02_a_slow_clock_and_a_rough_network_stay_inside_the_target", "[sim][guest]") {
  // A phone clock 150 ppm slow, Wi-Fi with up to 60 ms of jitter, and pings that put the phone's idea of
  // our clock 2 ms off: what the phone reports is wrong by that much, so it sounds that much off.
  const double worst = run(-150.0, Net{30ms, 60ms}, 2ms, 0.04);
  INFO("worst skew " << worst << " ms");
  REQUIRE(worst < api::kSkewTargetMs);
}
