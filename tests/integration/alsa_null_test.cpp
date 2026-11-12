#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "huysync/util/system_clock.hpp"

#include "alsa/alsa_output.hpp"

using namespace huysync;
using namespace std::chrono_literals;

// The ALSA "null" PCM accepts audio and discards it: the real backend code path, no sound, no hardware.

TEST_CASE("finding_18_negotiated_parameters_are_read_back", "[backends][integration][regression]") {
  // v12 never read back the negotiated rate or buffer and let ALSA's plug layer convert silently. Here
  // open() reports exactly what the device accepted, and nothing below converts.
  util::SystemClock clock;
  device::DeviceInfo info;
  info.id = DeviceId{"null"};
  auto out = backends::alsa::make_output(info, "null", clock);
  device::StreamRequest req;
  req.rate = SampleRate{44100};
  req.buffer_target = 40ms;
  req.period = 10ms;
  auto fmt = out->open(req);
  if (!fmt) {
    WARN("ALSA null PCM unavailable: " << fmt.error().describe());
    SKIP("no ALSA null PCM on this machine");
  }
  REQUIRE(fmt->rate.hz() > 0);
  REQUIRE(fmt->channels == 2);
  REQUIRE(fmt->buffer_size.count() >= 4 * 441 - 1);
  REQUIRE(fmt->period_size.count() > 0);
  REQUIRE(fmt->period_size.count() <= fmt->buffer_size.count());
}

TEST_CASE("ALSA output runs its wait / timing / write loop against the null PCM", "[backends][integration]") {
  util::SystemClock clock;
  device::DeviceInfo info;
  info.id = DeviceId{"null"};
  auto out = backends::alsa::make_output(info, "null", clock);
  auto fmt = out->open(device::StreamRequest{});
  if (!fmt) SKIP("no ALSA null PCM on this machine");
  std::vector<float> block(2 * 480, 0.0F);
  std::int64_t total = 0;
  for (int i = 0; i < 20; ++i) {
    const auto w = out->wait_writable(500ms);
    REQUIRE((w == device::WaitResult::kReady || w == device::WaitResult::kTimeout));
    const auto t = out->timing();
    REQUIRE(t.valid);
    REQUIRE(t.frames_queued >= 0);
    REQUIRE(t.frames_queued <= t.frames_written);
    auto r = out->write(block);
    REQUIRE(r.ok());
    total += static_cast<std::int64_t>(*r);
  }
  REQUIRE(total > 0);
  REQUIRE(out->timing().frames_written == total - 0);
  out->interrupt();
  REQUIRE(out->wait_writable(10s) != device::WaitResult::kError);
  out->close();
  REQUIRE(out->wait_writable(0ms) == device::WaitResult::kError);
}
