#include <catch2/catch_test_macros.hpp>

#include <cstring>

#include "wasapi/vad_logic.hpp"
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

TEST_CASE("w4_06_the_spare_is_only_ever_a_virtual_cable_never_something_that_sounds", "[windows]") {
  using backends::wasapi::choose_spare;
  using backends::wasapi::Endpoint;
  using backends::wasapi::FormFactor;
  // Outputs that make sound of their own: none of them is ever a spare (it would play the desktop unsynced).
  const std::vector<Endpoint> audible{
      {"speakers", "Speakers (Realtek)", FormFactor::kSpeakers, false},
      {"hdmi", "LG TV (NVIDIA High Definition Audio)", FormFactor::kDigitalAudioDisplayDevice, false},
      {"spdif", "Digital Output (S/PDIF)", FormFactor::kSpdif, false},
      {"phones", "Headphones", FormFactor::kHeadphones, false},
      {"bt", "Buds", FormFactor::kSpeakers, true}};
  CHECK_FALSE(choose_spare(audible, "speakers"));
  auto with_cable = audible;
  with_cable.push_back({"cable", "CABLE Input (VB-Audio Virtual Cable)", FormFactor::kSpeakers, false});
  CHECK(choose_spare(with_cable, "speakers") == std::optional<std::string>("cable"));
  CHECK_FALSE(choose_spare(with_cable, "cable"));  // never the default itself
  CHECK(backends::wasapi::is_virtual_cable(
      {"v", "VoiceMeeter Input (VB-Audio VoiceMeeter VAIO)", FormFactor::kSpeakers, false}));
  CHECK_FALSE(backends::wasapi::is_virtual_cable(
      {"t", "Living-room TV", FormFactor::kDigitalAudioDisplayDevice, false}));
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

TEST_CASE("w5_01_huygensyncs_own_output_is_preferred_over_a_cable", "[windows]") {
  using backends::wasapi::Endpoint;
  using backends::wasapi::FormFactor;
  const std::vector<Endpoint> eps{
      {"speakers", "Speakers (Realtek)", FormFactor::kSpeakers, false},
      {"cable", "CABLE Input (VB-Audio Virtual Cable)", FormFactor::kSpeakers, false},
      {"vad", "Speakers (HuygenSync)", FormFactor::kSpeakers, false}};
  CHECK(backends::wasapi::choose_spare(eps, "speakers") == std::optional<std::string>("vad"));
  CHECK(backends::wasapi::choose_spare(eps, "vad") == std::optional<std::string>("cable"));
}

namespace {
std::vector<std::byte> vad_reply(std::uint32_t version, std::uint32_t frames, std::size_t body_frames) {
  std::vector<std::byte> b(backends::wasapi::kVadHeaderBytes + body_frames * 8);
  const std::uint64_t first = 1000;
  const std::uint64_t dropped = 3;
  const std::int64_t next = 5'000'000;
  const std::uint32_t running = 1;
  std::memcpy(b.data(), &version, 4);
  std::memcpy(b.data() + 4, &frames, 4);
  std::memcpy(b.data() + 8, &first, 8);
  std::memcpy(b.data() + 16, &dropped, 8);
  std::memcpy(b.data() + 24, &next, 8);
  std::memcpy(b.data() + 32, &running, 4);
  for (std::size_t i = 0; i < body_frames * 2; ++i) {
    const float v = static_cast<float>(i);
    std::memcpy(b.data() + backends::wasapi::kVadHeaderBytes + i * 4, &v, 4);
  }
  return b;
}
}  // namespace

TEST_CASE("w5_02_the_drivers_reply_is_checked_before_it_is_read", "[windows]") {
  using backends::wasapi::parse_vad_read;
  std::vector<float> out(8);  // room for 4 frames
  const auto ok = vad_reply(1, 3, 3);
  auto c = parse_vad_read(ok, ok.size(), out);
  REQUIRE(c.ok());
  CHECK(c->frames == 3);
  CHECK(c->first_frame == 1000);
  CHECK(c->dropped == 3);
  CHECK(c->running);
  CHECK(out[5] == 5.0F);
  // 48 kHz on a 10 MHz counter: 3 frames are 625 ticks.
  CHECK(backends::wasapi::vad_first_frame_qpc(*c, 10'000'000) == 5'000'000 - 625);
  CHECK_FALSE(parse_vad_read(ok, 10, out).ok());             // shorter than the header
  CHECK_FALSE(parse_vad_read(ok, ok.size() + 1, out).ok());  // claims more than the buffer
  const auto other = vad_reply(2, 3, 3);
  CHECK_FALSE(parse_vad_read(other, other.size(), out).ok());  // another version
  const auto lying = vad_reply(1, 9, 3);
  CHECK_FALSE(parse_vad_read(lying, lying.size(), out).ok());  // count does not match length
  const auto big = vad_reply(1, 5, 5);
  CHECK_FALSE(parse_vad_read(big, big.size(), out).ok());  // more than `out` holds
}

TEST_CASE("w5_03_the_latency_told_to_the_driver_is_bounded", "[windows]") {
  using backends::wasapi::vad_latency_100ns;
  CHECK(vad_latency_100ns(std::chrono::milliseconds(243)) == 2'430'000);
  CHECK(vad_latency_100ns(std::chrono::milliseconds(-5)) == 0);
  CHECK(vad_latency_100ns(std::chrono::seconds(60)) == 50'000'000);
}
