#include "alsa/alsa_logic.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cerrno>

using namespace huysync;
using namespace huysync::backends::alsa;
using F = timeline::SampleFormat;

TEST_CASE("ALSA format preference: float, then the widest integer", "[backends]") {
  REQUIRE(choose_format({F::kS16, F::kF32, F::kS32}) == F::kF32);
  REQUIRE(choose_format({F::kS16, F::kS24}) == F::kS24);
  REQUIRE(choose_format({F::kS16, F::kS24In32}) == F::kS24In32);
  REQUIRE(choose_format({F::kS16}) == F::kS16);
  REQUIRE_FALSE(choose_format({}).has_value());
}

TEST_CASE("ALSA software parameters wake when the queue falls to target - period", "[backends]") {
  const auto p = compute_sw_params(7680, 480, 1920);
  REQUIRE(p.avail_min == 7680 - 1920 + 480);
  REQUIRE(p.start_threshold == 480);
  // Degenerate requests stay inside the buffer.
  REQUIRE(compute_sw_params(1024, 480, 50000).avail_min == 480);
  REQUIRE(compute_sw_params(1024, 2048, 100).start_threshold == 1024);
}

TEST_CASE("ALSA device ids round-trip and reject anything else", "[backends]") {
  const auto id = make_device_id("PCH", 3);
  REQUIRE(id == "alsa:hw:CARD=PCH,DEV=3");
  REQUIRE(pcm_name_from_id(id) == "hw:CARD=PCH,DEV=3");
  for (const char* bad :
       {"alsa:hw:CARD=PCH", "alsa:hw:CARD=a b,DEV=0", "alsa:hw:CARD=x,DEV=", "alsa:hw:CARD=x,DEV=999",
        "pw:foo", "alsa:hw:CARD=x;rm,DEV=0", "alsa:hw:CARD=,DEV=1"}) {
    INFO(bad);
    REQUIRE_FALSE(pcm_name_from_id(bad).has_value());
  }
}

TEST_CASE("ALSA devices are classified by name and driver", "[backends]") {
  REQUIRE(classify("HDA Intel PCH", "HDMI 0", "HDA-Intel") == device::DeviceKind::kHdmi);
  REQUIRE(classify("USB Audio", "USB Audio", "USB-Audio") == device::DeviceKind::kUsb);
  REQUIRE(classify("HDA Intel PCH", "ALC257 Analog", "HDA-Intel") == device::DeviceKind::kBuiltin);
  REQUIRE(classify("Card", "Headphones", "x") == device::DeviceKind::kJack);
}

TEST_CASE("ALSA errors map to typed error codes", "[backends]") {
  REQUIRE(map_error(-EPIPE) == ErrorCode::kUnderrun);
  REQUIRE(map_error(-ENODEV) == ErrorCode::kDisconnected);
  REQUIRE(map_error(-EBUSY) == ErrorCode::kBusy);
  REQUIRE(map_error(-EINVAL) == ErrorCode::kUnsupported);
  REQUIRE(map_error(-12345) == ErrorCode::kIo);
}

TEST_CASE("ALSA delay beyond our own buffer is reported as fixed", "[backends]") {
  // hw: device: the delay is exactly what we queued.
  REQUIRE(fixed_frames(1920, 7680, 7680 - 1920) == 0);
  // Bluetooth PCM: 1000 frames in the buffer, 7200 more (150 ms) in the codec and on the air.
  REQUIRE(fixed_frames(8200, 4800, 3800) == 7200);
  // Never negative, never more than the delay, and safe on an underrun (avail > buffer) or junk.
  REQUIRE(fixed_frames(100, 4800, 0) == 0);
  REQUIRE(fixed_frames(500, 4800, 9000) == 500);
  REQUIRE(fixed_frames(-5, 4800, 100) == 0);
  REQUIRE(fixed_frames(500, 0, 0) == 0);
}
