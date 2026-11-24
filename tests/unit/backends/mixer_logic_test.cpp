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
  std::vector<MixerElement> e(9);
  e[0] = {.name = "Master", .playback_switch = {0}, .playback_volume = {72}, .playback_max = 87};
  e[1] = {.name = "Headphone", .playback_switch = {0, 0}, .playback_volume = {0, 0}, .playback_max = 87};
  e[2] = {.name = "Speaker", .playback_switch = {0, 0}, .playback_volume = {87, 87}, .playback_max = 87};
  e[3] = {.name = "PCM", .playback_volume = {254, 254}, .playback_max = 255};
  e[4] = {.name = "Mic Boost", .playback_volume = {0, 0}, .playback_max = 3};
  e[5] = {.name = "IEC958", .index = 1, .playback_switch = {1}};
  e[6] = {.name = "Capture", .capture_switch = {1, 1}, .capture_volume = {63, 63}, .capture_max = 63};
  e[7] = {.name = "Internal Mic Boost", .playback_volume = {3, 3}, .playback_max = 3};
  e[8] = {.name = "Auto-Mute Mode", .enum_value = {0}, .enum_items = {"Disabled", "Enabled"}};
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
  // The headphone path the desktop left silent is raised (80 % of 0..87); the codec's automatic muting
  // is recorded as it is, for the jack route to set.
  REQUIRE(find(targets, "Headphone", C::kPlaybackVolume)->values == std::vector<long>{70, 70});
  REQUIRE(find(targets, "Auto-Mute Mode", C::kEnum)->values == std::vector<long>{0});
  // Nothing else gets louder than the user left it, and controls the daemon has no business with stay alone.
  REQUIRE(find(targets, "Master", C::kPlaybackVolume) == nullptr);
  REQUIRE(find(targets, "Speaker", C::kPlaybackVolume) == nullptr);
  REQUIRE(find(targets, "PCM", C::kPlaybackVolume) == nullptr);
  REQUIRE(find(targets, "IEC958", C::kPlaybackSwitch) == nullptr);
  REQUIRE(targets.size() == 9);
  REQUIRE(mixer_targets({}).empty());
}

TEST_CASE("mixer_02_what_was_found_is_recorded_and_read_back_exactly", "[ownership][backends]") {
  const auto card = laptop_card();
  const auto found = current_settings(card, mixer_targets(card));
  REQUIRE(found.size() == 9);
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

TEST_CASE("mixer_05_a_headphone_volume_the_user_set_is_left_alone", "[ownership][backends]") {
  auto card = laptop_card();
  card[1].playback_volume = {30, 30};  // above the silent tenth
  REQUIRE(find(mixer_targets(card), "Headphone", MixerControl::kPlaybackVolume) == nullptr);
  card[1].playback_volume = {8, 0};  // both at or under it: silent
  REQUIRE(find(mixer_targets(card), "Headphone", MixerControl::kPlaybackVolume) != nullptr);
}

TEST_CASE("mixer_06_the_jack_route_switches_speaker_headphone_and_automatic_muting",
          "[ownership][backends]") {
  using device::JackRoute;
  using C = MixerControl;
  const auto card = laptop_card();
  struct Want {
    JackRoute route;
    long speaker, headphone, auto_mute;
  };
  for (const Want w : {Want{JackRoute::kAuto, 1, 1, 1}, Want{JackRoute::kSpeakers, 1, 0, 0},
                       Want{JackRoute::kHeadphones, 0, 1, 0}, Want{JackRoute::kBoth, 1, 1, 0}}) {
    INFO(device::to_string(w.route));
    const auto t = jack_route_targets(card, w.route);
    REQUIRE(t.size() == 3);
    REQUIRE(find(t, "Speaker", C::kPlaybackSwitch)->values == std::vector<long>{w.speaker, w.speaker});
    REQUIRE(find(t, "Headphone", C::kPlaybackSwitch)->values == std::vector<long>{w.headphone, w.headphone});
    REQUIRE(find(t, "Auto-Mute Mode", C::kEnum)->values == std::vector<long>{w.auto_mute});
    // Every control it sets was recorded by the takeover, so release puts it back.
    const auto recorded = mixer_targets(card);
    for (const auto& s : t) REQUIRE(find(recorded, s.name, s.control) != nullptr);
  }
}

TEST_CASE("mixer_07_a_card_without_a_jack_is_not_switched", "[ownership][backends]") {
  std::vector<MixerElement> hdmi(1);
  hdmi[0] = {.name = "IEC958", .playback_switch = {1}};
  REQUIRE(jack_route_targets(hdmi, device::JackRoute::kHeadphones).empty());
  // A codec whose automatic muting has other item names: the first that is not "Disabled" turns it on.
  auto card = laptop_card();
  card[8].enum_items = {"Disabled", "Speaker Only", "Line Out+Speaker"};
  const auto t = jack_route_targets(card, device::JackRoute::kAuto);
  REQUIRE(find(t, "Auto-Mute Mode", MixerControl::kEnum)->values == std::vector<long>{1});
}

TEST_CASE("mixer_08_an_enumerated_control_round_trips_through_the_record", "[ownership][backends]") {
  const auto back = parse_mixer_settings("Auto-Mute Mode:0:en=1");
  REQUIRE(back.ok());
  REQUIRE(back->front().control == MixerControl::kEnum);
  REQUIRE(format_mixer_settings(*back, 4096) == "Auto-Mute Mode:0:en=1");
}

TEST_CASE("mixer_09_independent_headphones_are_recorded_and_turned_on_with_both_outputs",
          "[ownership][backends]") {
  using C = MixerControl;
  auto card = laptop_card();
  REQUIRE(independent_targets(card).empty());  // not set up: the jack route applies
  card.push_back({.name = "Independent HP", .enum_value = {0}, .enum_items = {"Disabled", "Enabled"}});
  // The takeover records it, so release puts it back.
  REQUIRE(find(mixer_targets(card), "Independent HP", C::kEnum)->values == std::vector<long>{0});
  const auto t = independent_targets(card);
  REQUIRE(find(t, "Independent HP", C::kEnum)->values == std::vector<long>{1});
  REQUIRE(find(t, "Auto-Mute Mode", C::kEnum)->values == std::vector<long>{0});  // speakers keep playing
  REQUIRE(find(t, "Speaker", C::kPlaybackSwitch)->values == std::vector<long>{1, 1});
  REQUIRE(find(t, "Headphone", C::kPlaybackSwitch)->values == std::vector<long>{1, 1});
  const auto recorded = mixer_targets(card);
  for (const auto& s : t) REQUIRE(find(recorded, s.name, s.control) != nullptr);
}

TEST_CASE("mixer_10_a_speaker_the_desktop_turned_down_is_raised_like_the_headphones",
          "[ownership][backends]") {
  // What PipeWire leaves while headphones are plugged in: the speakers' own level at the bottom. With
  // independent headphones the speakers then play silence, so the takeover raises them too.
  using C = MixerControl;
  auto card = laptop_card();
  card[2].playback_volume = {0, 0};
  const auto targets = mixer_targets(card);
  REQUIRE(find(targets, "Speaker", C::kPlaybackVolume)->values == std::vector<long>{87, 87});  // 0 dB
  REQUIRE(find(targets, "Headphone", C::kPlaybackVolume)->values == std::vector<long>{70, 70});
  // A silent master is raised to the headphone level, never to the top.
  card[0].playback_volume = {4};
  REQUIRE(find(mixer_targets(card), "Master", C::kPlaybackVolume)->values == std::vector<long>{70});
  // It is recorded first, so release turns the speakers back down as the desktop had them.
  const auto found = current_settings(card, mixer_targets(card));
  REQUIRE(find(found, "Speaker", C::kPlaybackVolume)->values == std::vector<long>{0, 0});
}
