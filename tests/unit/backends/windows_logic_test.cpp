#include <catch2/catch_test_macros.hpp>

#include "wasapi/wasapi_logic.hpp"
#include "winrt_bt/winrt_bt_logic.hpp"

using namespace huysync;
using namespace huysync::backends;
using namespace std::chrono_literals;

TEST_CASE("WASAPI endpoints are classified", "[backends][windows]") {
  using wasapi::FormFactor;
  REQUIRE(wasapi::classify(FormFactor::kSpeakers, "BTHENUM") == device::DeviceKind::kBluetooth);
  REQUIRE(wasapi::classify(FormFactor::kSpeakers, "USB") == device::DeviceKind::kUsb);
  REQUIRE(wasapi::classify(FormFactor::kDigitalAudioDisplayDevice, "HDAUDIO") == device::DeviceKind::kHdmi);
  REQUIRE(wasapi::classify(FormFactor::kHeadphones, "HDAUDIO") == device::DeviceKind::kJack);
  REQUIRE(wasapi::classify(FormFactor::kSpeakers, "HDAUDIO") == device::DeviceKind::kBuiltin);
}

TEST_CASE("WASAPI ids and strings round-trip", "[backends][windows]") {
  const std::string ep = "{0.0.0.00000000}.{6a1f1e1c-1b2a-4c3d-9e8f-0123456789ab}";
  REQUIRE(wasapi::endpoint_from_id(wasapi::make_device_id(ep)) == ep);
  REQUIRE_FALSE(wasapi::endpoint_from_id("wasapi:").has_value());
  REQUIRE_FALSE(wasapi::endpoint_from_id("pw:x").has_value());
  const std::string text = "Lautsprecher (Kopfhörer) \xF0\x9F\x8E\xB5";  // includes a non-BMP character
  REQUIRE(wasapi::utf16_to_utf8(wasapi::utf8_to_utf16(text)) == text);
  const std::u16string lone{u'a', static_cast<char16_t>(0xD800), u'b'};
  REQUIRE(wasapi::utf16_to_utf8(lone) ==
          "a\xEF\xBF\xBD"
          "b");
}

TEST_CASE("IAudioClock readings convert to frames and time", "[backends][windows]") {
  REQUIRE(wasapi::position_to_frames(10'000'000, 10'000'000, 48000) == 48000);
  REQUIRE(wasapi::position_to_frames(48000 * 3600ULL * 24 * 400, 48000, 48000) == 48000LL * 3600 * 24 * 400);
  REQUIRE(wasapi::position_to_frames(5, 0, 48000) == 0);
  REQUIRE(wasapi::qpc100ns_to_time(10'000'000) == TimePoint{1s});
  REQUIRE(wasapi::to_reference_time(10ms) == 100'000);
}

TEST_CASE("Windows Bluetooth addresses convert both ways", "[backends][windows]") {
  REQUIRE(winrt_bt::address_to_u64("AA:BB:CC:DD:EE:01") == 0xAABBCCDDEE01ULL);
  REQUIRE(winrt_bt::u64_to_address(0xAABBCCDDEE01ULL) == "AA:BB:CC:DD:EE:01");
  REQUIRE_FALSE(winrt_bt::address_to_u64("AA:BB").has_value());
  REQUIRE(winrt_bt::u64_to_address(*winrt_bt::address_to_u64("0a:0b:0c:0d:0e:0f")) == "0A:0B:0C:0D:0E:0F");
}

TEST_CASE("w4_06_the_spare_output_is_the_one_least_likely_to_be_listened_to", "[windows]") {
  using backends::wasapi::choose_spare;
  using backends::wasapi::Endpoint;
  using backends::wasapi::FormFactor;
  const std::vector<Endpoint> all{{"speakers", FormFactor::kSpeakers, false},
                                  {"hdmi", FormFactor::kDigitalAudioDisplayDevice, false},
                                  {"phones", FormFactor::kHeadphones, false},
                                  {"bt", FormFactor::kSpeakers, true},
                                  {"spdif", FormFactor::kSpdif, false}};
  CHECK(choose_spare(all, "speakers") == std::optional<std::string>("spdif"));
  CHECK(choose_spare(all, "spdif") == std::optional<std::string>("hdmi"));  // never the default itself
  // A laptop with speakers and headphones only: the speakers may serve, the headphones never.
  CHECK(choose_spare({{"speakers", FormFactor::kSpeakers, false}, {"phones", FormFactor::kHeadphones, false}},
                     "phones") == std::optional<std::string>("speakers"));
  // Only the default and a person's own ears: no spare at all.
  CHECK_FALSE(choose_spare({{"speakers", FormFactor::kSpeakers, false},
                            {"headset", FormFactor::kHeadset, false},
                            {"bt", FormFactor::kHeadphones, true}},
                           "speakers"));
  CHECK_FALSE(choose_spare({}, "x"));
}

TEST_CASE("w4_07_exclusive_formats_float_first_and_24_bits_written_high", "[windows]") {
  const auto& f = backends::wasapi::exclusive_formats();
  REQUIRE(f.size() == 4);
  CHECK(f.front().is_float);
  CHECK(f.front().write_as == timeline::SampleFormat::kF32);
  for (const auto& x : f) {
    CHECK(x.valid_bits <= x.container_bits);
    // The engine's samples must fill the container as Windows reads it: 24 valid bits sit high.
    CHECK(x.write_as != timeline::SampleFormat::kS24In32);
    CHECK(timeline::bytes_per_sample(x.write_as) * 8 == x.container_bits);
  }
}
