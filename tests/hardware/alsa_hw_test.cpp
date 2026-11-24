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

// HARDWARE: on a card whose headphone jack has a PCM of its own (after scripts/setup_independent_
// headphones.sh), the speakers and the headphones open at the same time and both take audio. Needs
// headphones plugged in; skipped when the machine has no such card. Plays silence only.
TEST_CASE("speakers and headphones of one card play at the same time", "[hardware]") {
  util::SystemClock clock;
  auto p = backends::alsa::make_provider(clock);
  const auto devices = p->enumerate();
  const device::DeviceInfo* headphones = nullptr;
  const device::DeviceInfo* speakers = nullptr;
  for (const auto& d : devices) {
    if (d.name.ends_with(": Headphones")) headphones = &d;
    if (d.name.ends_with(": Speakers")) speakers = &d;
  }
  if (headphones == nullptr || speakers == nullptr) SKIP("no card with headphones of their own here");
  auto a = p->create(speakers->id);
  auto b = p->create(headphones->id);
  REQUIRE(a != nullptr);
  REQUIRE(b != nullptr);
  REQUIRE(a->open(device::StreamRequest{}).ok());
  REQUIRE(b->open(device::StreamRequest{}).ok());
  std::vector<float> silence(2 * 480, 0.0F);
  for (int i = 0; i < 50; ++i) {
    for (auto* out : {a.get(), b.get()}) {
      REQUIRE(out->wait_writable(500ms) == device::WaitResult::kReady);
      REQUIRE(out->write(silence).ok());
    }
  }
}
