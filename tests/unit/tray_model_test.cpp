#include "tray_model.hpp"

#include <catch2/catch_test_macros.hpp>

#include "tray_icon.hpp"

using namespace huysync;
using huysync::api::Json;
using huysync::tray::Local;
using huysync::tray::TrayModel;

namespace {
Json frame(double volume, bool active, bool night = false, double sleep_s = 0.0, const char* scene = "") {
  return Json{{"engine", {{"volume", volume}, {"source_active", active}, {"source", "loopback:Main zone"}}},
              {"group",
               {{"night", night},
                {"sleep_remaining_s", sleep_s},
                {"scene", {{"current", scene}}},
                {"voice", {{"dialogue", false}}},
                {"sync", {{"verdict", "in sync"}}}}}};
}
}  // namespace

TEST_CASE("the tray shows the group as media controls: playing, paused (muted) or stopped", "[tray]") {
  TrayModel m;
  REQUIRE(m.playback_status() == "Stopped");  // not connected
  REQUIRE_FALSE(m.play().has_value());
  m.set_connected(true);
  REQUIRE(m.update(frame(0.8, true)));
  REQUIRE_FALSE(m.update(frame(0.8, true)));  // nothing changed: the desktop is not bothered
  REQUIRE(m.playback_status() == "Playing");
  REQUIRE(m.title() == "This computer's sound");  // what it is, not the stream's name
  // Pause mutes; Play goes back to the volume it had.
  auto r = m.play_pause();
  REQUIRE(r->method == "group.set_volume");
  REQUIRE(r->params["gain"] == 0.0);
  m.update(frame(0.0, true));
  REQUIRE(m.playback_status() == "Paused");
  REQUIRE(m.play_pause()->params["gain"] == 0.8);
  // MPRIS's volume is 0..1 even when the group is louder than unity.
  m.update(frame(2.0, true));
  REQUIRE(m.volume() == 1.0);
  REQUIRE(m.set_volume(1.7)->params["gain"] == 1.0);
  REQUIRE(m.scroll(1)->params["gain"].get<double>() > 2.0);
}

TEST_CASE("next and previous go through the saved scenes, wrapping around", "[tray]") {
  TrayModel m;
  m.set_connected(true);
  REQUIRE_FALSE(m.next_scene(1).has_value());  // no scenes yet
  m.set_scenes({"Evening", "Movie", "Party"});
  m.update(frame(1.0, true, false, 0.0, "Party"));
  REQUIRE(m.next_scene(1)->params["name"] == "Evening");
  REQUIRE(m.next_scene(-1)->params["name"] == "Movie");
  m.update(frame(1.0, true, false, 0.0, ""));
  REQUIRE(m.next_scene(1)->params["name"] == "Evening");
}

TEST_CASE("the tray menu toggles and steps through the sleep timer", "[tray]") {
  TrayModel m;
  m.set_connected(true);
  m.update(frame(1.0, true, true, 14 * 60.0));
  const auto items = m.menu();
  REQUIRE(items[3].label == "Night mode");
  REQUIRE(items[3].on);
  REQUIRE(items[6].label == "Sleep: 14 min left, 30 min");
  REQUIRE(m.activate(TrayModel::kNight).first->params["on"] == false);
  REQUIRE(m.activate(TrayModel::kSleep).first->params["minutes"] == 30);
  REQUIRE(m.activate(TrayModel::kDialogue).first->params["dialogue"] == true);
  REQUIRE(m.activate(TrayModel::kOpen).second == Local::kOpen);
  REQUIRE(m.activate(TrayModel::kQuit).second == Local::kQuit);
  REQUIRE(m.tooltip() == "HuygenSync: in sync");
  m.set_connected(false);
  REQUIRE_FALSE(m.menu()[2].enabled);  // Mute: nothing to send it to
  REQUIRE(m.menu()[8].enabled);        // Quit always works
  REQUIRE_FALSE(m.activate(TrayModel::kNight).first.has_value());
  REQUIRE(m.tooltip() == "HuygenSync: not running");
}

TEST_CASE("tray_icon_is_the_mark_with_its_bobs_in_the_sync_colour", "[tray]") {
  using huysync::tray::icon_argb;
  using huysync::tray::sync_level;
  using huysync::tray::SyncLevel;
  REQUIRE(sync_level("in_sync", true) == SyncLevel::kInSync);
  REQUIRE(sync_level("acceptable", true) == SyncLevel::kDrifting);
  REQUIRE(sync_level("out_of_sync", true) == SyncLevel::kOut);
  REQUIRE(sync_level("in_sync", false) == SyncLevel::kIdle);  // not connected: grey
  REQUIRE(sync_level("", true) == SyncLevel::kIdle);
  for (const int size : {16, 22, 32, 48}) {
    const auto px = icon_argb(size, SyncLevel::kInSync);
    REQUIRE(px.size() == static_cast<std::size_t>(size * size * 4));
    const auto at = [&](double ux, double uy) {
      const auto x = static_cast<std::size_t>(ux / 64.0 * size);
      const auto y = static_cast<std::size_t>(uy / 64.0 * size);
      return (y * static_cast<std::size_t>(size) + x) * 4;
    };
    REQUIRE(px[at(1, 1)] == 0);    // a corner: clear, it sits on the panel
    REQUIRE(px[at(32, 56)] == 0);  // between the bobs
    const auto bob = at(20, 48);   // inside the left bob, off its cap and cone ring: opaque, green
    REQUIRE(px[bob] == 255);
    REQUIRE(px[bob + 2] > px[bob + 1]);  // more green than red
    REQUIRE(px[at(32, 25)] > 128);       // where the two waves cross
    REQUIRE(px[at(32, 40)] == 0);        // under the crossbar, between the rods
  }
  const auto out = icon_argb(32, SyncLevel::kOut);
  const std::size_t bob = (static_cast<std::size_t>(48 * 32 / 64) * 32 + 20 * 32 / 64) * 4;
  REQUIRE(out[bob + 1] > out[bob + 2]);  // out of sync: more red than green
}
