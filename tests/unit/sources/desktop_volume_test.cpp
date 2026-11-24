#include "huysync/source/desktop_volume.hpp"

#include <catch2/catch_test_macros.hpp>

using huysync::source::VolumeEcho;

TEST_CASE("volume_01_our_own_changes_are_not_reported_back", "[sources][volume]") {
  VolumeEcho e;
  e.sent(0.5);
  e.sent(0.6);
  e.sent(0.7);
  // Echoes in order, one skipped by the desktop: none is the user's.
  REQUIRE_FALSE(e.heard(0.5));
  REQUIRE_FALSE(e.heard(0.7));
  // Then a volume key.
  REQUIRE(e.heard(0.4) == 0.4);
  REQUIRE(e.heard(0.35) == 0.35);
}

TEST_CASE("volume_02_a_late_echo_after_a_key_press_is_the_users", "[sources][volume]") {
  VolumeEcho e;
  e.sent(0.5);
  // The user pressed a key before our value showed: theirs is reported, and the group follows it.
  REQUIRE(e.heard(0.8) == 0.8);
  REQUIRE(e.heard(0.9) == 0.9);
}

TEST_CASE("volume_03_a_new_sink_does_not_drag_the_group_to_its_starting_value", "[sources][volume]") {
  VolumeEcho e;
  e.new_sink(0.3);
  REQUIRE_FALSE(e.heard(1.0));  // its default
  REQUIRE_FALSE(e.heard(0.3));  // ours, shown
  REQUIRE(e.heard(0.25) == 0.25);
  // A sink that never shows ours follows the user after a few values all the same.
  VolumeEcho stuck;
  stuck.new_sink(0.3);
  for (int i = 0; i < VolumeEcho::kStartingValues; ++i) REQUIRE_FALSE(stuck.heard(1.0));
  REQUIRE(stuck.heard(0.9) == 0.9);
}
