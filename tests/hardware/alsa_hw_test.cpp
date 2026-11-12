#include <catch2/catch_test_macros.hpp>

#include "huysync/util/system_clock.hpp"

#include "alsa/alsa_output.hpp"

using namespace huysync;
using namespace std::chrono_literals;

// HARDWARE: enumerates the machine's sound cards and opens the first playback device. Never run by the
// gate (label "hardware"). Plays silence only.
TEST_CASE("ALSA enumerates real cards and opens one", "[hardware]") {
  util::SystemClock clock;
  auto p = backends::alsa::make_provider(clock);
  const auto devices = p->enumerate();
  REQUIRE_FALSE(devices.empty());
  auto out = p->create(devices.front().id);
  REQUIRE(out != nullptr);
  auto fmt = out->open(device::StreamRequest{});
  REQUIRE(fmt.ok());
  std::vector<float> silence(2 * 480, 0.0F);
  for (int i = 0; i < 50; ++i) {
    REQUIRE(out->wait_writable(500ms) == device::WaitResult::kReady);
    REQUIRE(out->write(silence).ok());
  }
  const auto t = out->timing();
  REQUIRE(t.valid);
  REQUIRE(t.timestamp.time_since_epoch().count() > 0);
}
