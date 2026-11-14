#include "linux_ownership/mixer_logic.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "huysync/ownership/takeover_platform.hpp"

using namespace huysync;
using namespace huysync::backends::linux_ownership;

namespace {

// The laptop card the mixer problem was found on (ALC236), as the desktop leaves it when it lets go:
// outputs muted, microphone at full gain with full boost.
std::vector<MixerElement> laptop_card() {
  std::vector<MixerElement> e(8);
  e[0] = {.name = "Master", .playback_switch = {0}, .playback_volume = {72}, .playback_max = 87};
  e[1] = {.name = "Headphone", .playback_switch = {0, 0}, .playback_volume = {0, 0}, .playback_max = 87};
  e[2] = {.name = "Speaker", .playback_switch = {0, 0}, .playback_volume = {87, 87}, .playback_max = 87};
  e[3] = {.name = "PCM", .playback_volume = {254, 254}, .playback_max = 255};
  e[4] = {.name = "Mic Boost", .playback_volume = {0, 0}, .playback_max = 3};
  e[5] = {.name = "IEC958", .index = 1, .playback_switch = {1}};
  e[6] = {.name = "Capture", .capture_switch = {1, 1}, .capture_volume = {63, 63}, .capture_max = 63};
  e[7] = {.name = "Internal Mic Boost", .playback_volume = {3, 3}, .playback_max = 3};
  return e;
}

const MixerSetting* find(const std::vector<MixerSetting>& v, std::string_view name, MixerControl control) {
  const auto it = std::find_if(v.begin(), v.end(),
                               [&](const MixerSetting& s) { return s.name == name && s.control == control; });
  return it == v.end() ? nullptr : &*it;
}

}  // namespace

TEST_CASE("mixer_01_outputs_are_unmuted_and_the_microphone_gets_a_usable_gain", "[ownership][backends]") {
  const auto targets = mixer_targets(laptop_card());
  using C = MixerControl;
  REQUIRE(find(targets, "Master", C::kPlaybackSwitch)->values == std::vector<long>{1});
  REQUIRE(find(targets, "Speaker", C::kPlaybackSwitch)->values == std::vector<long>{1, 1});
  REQUIRE(find(targets, "Headphone", C::kPlaybackSwitch)->values == std::vector<long>{1, 1});
  REQUIRE(find(targets, "Capture", C::kCaptureSwitch)->values == std::vector<long>{1, 1});
  REQUIRE(find(targets, "Capture", C::kCaptureVolume)->values == std::vector<long>{38, 38});  // 60 % of 0..63
  REQUIRE(find(targets, "Internal Mic Boost", C::kPlaybackVolume)->values == std::vector<long>{0, 0});
  REQUIRE(find(targets, "Mic Boost", C::kPlaybackVolume)->values == std::vector<long>{0, 0});
  // Nothing gets louder than the user left it, and controls the daemon has no business with stay alone.
  REQUIRE(find(targets, "Master", C::kPlaybackVolume) == nullptr);
  REQUIRE(find(targets, "Speaker", C::kPlaybackVolume) == nullptr);
  REQUIRE(find(targets, "PCM", C::kPlaybackVolume) == nullptr);
  REQUIRE(find(targets, "IEC958", C::kPlaybackSwitch) == nullptr);
  REQUIRE(targets.size() == 7);
  REQUIRE(mixer_targets({}).empty());
}

TEST_CASE("mixer_02_what_was_found_is_recorded_and_read_back_exactly", "[ownership][backends]") {
  const auto card = laptop_card();
  const auto found = current_settings(card, mixer_targets(card));
  REQUIRE(found.size() == 7);
  REQUIRE(find(found, "Master", MixerControl::kPlaybackSwitch)->values == std::vector<long>{0});
  REQUIRE(find(found, "Capture", MixerControl::kCaptureVolume)->values == std::vector<long>{63, 63});
  REQUIRE(find(found, "Internal Mic Boost", MixerControl::kPlaybackVolume)->values ==
          std::vector<long>{3, 3});

  const std::string text = format_mixer_settings(found, ownership::kMaxActionDetail);
  REQUIRE(text.starts_with("Master:0:ps=0|Headphone:0:ps=0,0|"));
  // The record accepts it as an action's detail, and it parses back to the same settings.
  REQUIRE(ownership::is_valid_action({ownership::ActionKind::kPrepareMixer, "0", text}));
  const auto back = parse_mixer_settings(text);
  REQUIRE(back.ok());
  REQUIRE(*back == found);
}

TEST_CASE("mixer_03_a_card_that_cannot_be_recorded_is_left_alone", "[ownership][backends]") {
  // A name outside the record's alphabet is never a target, so it is never written either.
  std::vector<MixerElement> odd(1);
  odd[0] = {.name = "Speaker|x", .playback_switch = {0}};
  REQUIRE(mixer_targets(odd).empty());
  REQUIRE(format_mixer_settings({{"Speaker|x", 0, MixerControl::kPlaybackSwitch, {0}}}, 4096).empty());
  REQUIRE(format_mixer_settings({{"Master", 0, MixerControl::kPlaybackSwitch, {}}}, 4096).empty());
  // Too long for the record: nothing, rather than half of it.
  const auto card = laptop_card();
  REQUIRE(format_mixer_settings(current_settings(card, mixer_targets(card)), 20).empty());
}

TEST_CASE("mixer_04_a_damaged_record_is_refused", "[ownership][backends]") {
  for (const char* bad :
       {"", "Master", "Master:0", "Master:0:ps", "Master:0:xx=1", "Master:x:ps=1",
        "Master:0:ps=", "Master:0:ps=1,", "Master:0:ps=one", "Master:0:ps=1|", "Master:300:ps=1",
        "Master:0:pv=99999999999", ":0:ps=1", "Ma/ster:0:ps=1", "Master:0:ps=1:extra"}) {
    INFO(bad);
    REQUIRE_FALSE(parse_mixer_settings(bad).ok());
  }
  REQUIRE(parse_mixer_settings("Master:0:ps=1").ok());
  REQUIRE(parse_mixer_settings("Line Out:2:pv=-5,7").ok());
}
