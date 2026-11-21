#include "huysync/api/codec_governor.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using namespace huysync::api;
using device::Codec;
using namespace std::chrono_literals;

namespace {

CodecSpeaker speaker(const char* id, std::vector<Codec> offered, std::optional<Codec> current = Codec::kSbc,
                     std::optional<int> rssi = std::nullopt) {
  return CodecSpeaker{DeviceId{id}, std::move(offered), current, rssi, false};
}

Codec pick_of(const std::vector<CodecPick>& picks, const char* id) {
  for (const auto& p : picks) {
    if (p.id == DeviceId{id}) return p.codec;
  }
  FAIL("no pick for " << id);
  return Codec::kOther;
}

const std::vector<Codec> kAll{Codec::kSbc, Codec::kAac, Codec::kAptx, Codec::kAptxHd, Codec::kLdac};
const TimePoint t0{std::chrono::seconds(1000)};

}  // namespace

TEST_CASE("plan_codecs gives each speaker the best it offers when the radio has room", "[api][codec]") {
  const auto picks = plan_codecs({speaker("a", kAll), speaker("b", {Codec::kSbc, Codec::kAac})});
  REQUIRE(pick_of(picks, "a") == Codec::kLdac);
  REQUIRE(pick_of(picks, "b") == Codec::kAac);  // AAC sounds better than SBC, and costs less
  REQUIRE(picks[0].reason == "the best it offers");
}

TEST_CASE("plan_codecs fits a crowded group into the airtime budget, costliest first", "[api][codec]") {
  const auto picks = plan_codecs({speaker("a", kAll), speaker("b", kAll), speaker("c", kAll)}, 1200);
  int total = 0;
  for (const auto& p : picks) total += codec_kbps(p.codec);
  REQUIRE(total <= 1200);
  // Nobody is pushed below AAC when AAC is enough for everyone.
  for (const auto& p : picks) REQUIRE(codec_kbps(p.codec) >= codec_kbps(Codec::kAac));
  REQUIRE(picks[0].reason.find("share the radio") != std::string::npos);
  // A group that cannot fit keeps the cheapest codecs it has, rather than looping.
  const auto over = plan_codecs({speaker("a", {Codec::kSbc}), speaker("b", {Codec::kSbc})}, 300);
  REQUIRE(pick_of(over, "a") == Codec::kSbc);
}

TEST_CASE("plan_codecs holds a weak or struggling link to a light codec", "[api][codec]") {
  auto weak = speaker("weak", kAll, Codec::kLdac, -82);
  auto ok = speaker("ok", kAll, Codec::kLdac, -55);
  auto bad = speaker("bad", {Codec::kSbc, Codec::kLdac});
  bad.struggling = true;
  const auto picks = plan_codecs({weak, ok, bad}, 5000);
  REQUIRE(pick_of(picks, "weak") == Codec::kAac);
  REQUIRE(pick_of(picks, "ok") == Codec::kLdac);
  REQUIRE(pick_of(picks, "bad") == Codec::kSbc);
  // Only codecs we have no name for, or none at all: nothing to choose.
  REQUIRE(plan_codecs({speaker("x", {})}).empty());
}

TEST_CASE("the governor switches only when the group changes or a speaker keeps struggling", "[api][codec]") {
  CodecGovernor g(CodecGovernor::Config{5000, 10min, 60s});  // room for both at their best
  const std::vector<CodecSpeaker> group{speaker("a", kAll, Codec::kSbc), speaker("b", kAll, Codec::kLdac)};
  // Nothing changed: the group keeps what it plays, even if a better plan exists.
  REQUIRE(g.decide(group, false, false, t0).empty());
  // A speaker joined: the plan is applied, but never while a calibration runs.
  REQUIRE(g.decide(group, true, true, t0).empty());
  const auto picks = g.decide(group, true, false, t0);
  REQUIRE(picks.size() == 1);
  REQUIRE(picks[0].id == DeviceId{"a"});
  REQUIRE(picks[0].codec == Codec::kLdac);
  g.switched(DeviceId{"a"}, t0);
  // Within ten minutes it is left alone, whatever happens.
  REQUIRE(g.decide(group, true, false, t0 + 5min).empty());
  // b glitches: poor for under a minute is not struggling; over a minute, it steps down, at once.
  g.observe(DeviceId{"b"}, true, t0);
  REQUIRE_FALSE(g.struggling(DeviceId{"b"}, t0 + 30s));
  REQUIRE(g.decide(group, false, false, t0 + 30s).empty());
  const auto down = g.decide(group, false, false, t0 + 61s);
  REQUIRE(down.size() == 1);
  REQUIRE(down[0].id == DeviceId{"b"});
  REQUIRE(codec_kbps(down[0].codec) < codec_kbps(Codec::kLdac));
  // A good reading ends the struggle; the switch itself starts a fresh one.
  g.observe(DeviceId{"b"}, false, t0 + 62s);
  REQUIRE_FALSE(g.struggling(DeviceId{"b"}, t0 + 200s));
  g.observe(DeviceId{"b"}, true, t0 + 300s);
  g.switched(DeviceId{"b"}, t0 + 400s);
  REQUIRE_FALSE(g.struggling(DeviceId{"b"}, t0 + 500s));
}
