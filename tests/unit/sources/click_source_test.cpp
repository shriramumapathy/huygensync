#include "click_source.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>
#include <vector>

#include "default_source_factory.hpp"

using namespace huysync;
using namespace huysync::sources;

namespace {
// Left-channel samples of `frames` frames, read in uneven pieces so a tick may straddle two reads.
std::vector<float> pull(source::AudioSource& src, std::size_t frames) {
  std::vector<float> out;
  std::vector<std::byte> buf(8 * 977);
  while (out.size() < frames) {
    const std::size_t want = std::min<std::size_t>(977, frames - out.size());
    auto r = src.read(std::span<std::byte>(buf.data(), want * 8), Duration{0});
    REQUIRE(r);
    REQUIRE_FALSE(r->end_of_stream);
    for (std::size_t i = 0; i < r->bytes / 8; ++i) {
      float l = 0.0F;
      float rt = 0.0F;
      std::memcpy(&l, buf.data() + 8 * i, 4);
      std::memcpy(&rt, buf.data() + 8 * i + 4, 4);
      REQUIRE(l == rt);
      out.push_back(l);
    }
  }
  return out;
}
}  // namespace

TEST_CASE("click_01_ticks_start_exactly_one_period_apart_and_are_silent_between", "[sources][click]") {
  ClickSource src(std::chrono::milliseconds(500), 0.5F);
  REQUIRE(src.info().name == "click");
  const auto s = pull(src, 48000 * 2);
  const std::size_t period = 24000;
  for (std::size_t tick = 0; tick < 4; ++tick) {
    const std::size_t at = tick * period;
    float peak = 0.0F;
    for (std::size_t i = at; i < at + 480; ++i) peak = std::max(peak, std::fabs(s[i]));
    REQUIRE(peak > 0.2F);   // audible within the first 10 ms
    REQUIRE(peak <= 0.5F);  // never above the asked amplitude
    for (std::size_t i = at + 1440; i < at + period; ++i) REQUIRE(s[i] == 0.0F);
    // Every tick is the same waveform: the start is sample-exact, not drifting.
    for (std::size_t i = 0; i < 200; ++i) REQUIRE(s[at + i] == s[i]);
  }
}

TEST_CASE("click_02_the_factory_offers_it_and_checks_its_parameters", "[sources][click]") {
  DefaultSourceFactory f;
  bool listed = false;
  for (const auto& k : f.kinds()) listed = listed || k.name == "click";
  REQUIRE(listed);
  REQUIRE(f.create("click", api::Json::object()).ok());
  REQUIRE(f.create("click", api::Json{{"period_ms", 2000}, {"amplitude", 0.3}}).ok());
  REQUIRE_FALSE(f.create("click", api::Json{{"period_ms", 5}}).ok());
  REQUIRE_FALSE(f.create("click", api::Json{{"period_ms", 60000}}).ok());
  REQUIRE_FALSE(f.create("click", api::Json{{"frequency", 440}}).ok());
}
