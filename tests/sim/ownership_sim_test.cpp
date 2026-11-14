#include <catch2/catch_test_macros.hpp>

#include "huysync/config/filesystem.hpp"
#include "huysync/ownership/ownership_coordinator.hpp"

#include "fake/fake_takeover.hpp"
#include "support/temp_dir.hpp"

using namespace huysync;
using namespace huysync::ownership;
using backends::fake::FakeTakeoverPlatform;
using backends::fake::SimulatedKill;

// The promise of the redesign: whatever instant the daemon dies at, the next start (or `huysyncd
// --release`) puts the desktop back exactly as it was. The record is a real file in a real directory; each
// "process" is a new FileStore and a new coordinator over it.
TEST_CASE("ownership_13_a_kill_at_any_point_is_restored_by_the_next_process", "[ownership][sim]") {
  int points = 0;
  for (const auto point :
       {FakeTakeoverPlatform::KillPoint::kBeforeEffect, FakeTakeoverPlatform::KillPoint::kAfterEffect}) {
    for (int n = 0; n < 9; ++n) {
      test::TempDir dir;
      auto fs = config::make_std_filesystem();
      FakeTakeoverPlatform platform;
      const auto before = platform.state();
      platform.kill_at(n, point);
      bool killed = false;
      {
        config::FileStore store(*fs, dir.path());
        OwnershipCoordinator dying(platform, store);
        try {
          (void)dying.take_over();
        } catch (const SimulatedKill&) {
          killed = true;
        }
      }  // no release(): the process is gone
      REQUIRE(killed);
      platform.process_died();

      config::FileStore store(*fs, dir.path());
      OwnershipCoordinator next(platform, store);
      const auto record = next.has_record();
      REQUIRE(record.ok());
      REQUIRE(*record);
      REQUIRE(next.release().ok());
      INFO("killed at apply " << n
                              << (point == FakeTakeoverPlatform::KillPoint::kBeforeEffect ? " before"
                                                                                          : " after")
                              << " its effect");
      REQUIRE(platform.state() == before);
      REQUIRE_FALSE(fs->exists(dir.path() / kJournalKey));
      ++points;
    }
  }
  REQUIRE(points == 18);
}

TEST_CASE("ownership_14_a_daemon_killed_while_owning_is_restored_then_takes_over_again", "[ownership][sim]") {
  test::TempDir dir;
  auto fs = config::make_std_filesystem();
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  {
    config::FileStore store(*fs, dir.path());
    OwnershipCoordinator dying(platform, store);
    REQUIRE(dying.take_over().ok());
  }  // SIGKILL while playing
  platform.process_died();
  // Bluetooth is still ours on "disk" and in the system; the cards went back by themselves.
  REQUIRE_FALSE(platform.state().session_bluetooth);

  config::FileStore store(*fs, dir.path());
  OwnershipCoordinator next(platform, store);
  const auto calls = platform.log().size();
  REQUIRE(next.take_over().ok());
  // The restart first undid the dead process's record, then took over from a clean desktop.
  REQUIRE(platform.log()[calls].starts_with("undo "));
  REQUIRE(next.status().state == device::OwnershipState::kOwned);
  REQUIRE(next.status().problems.empty());
  REQUIRE(next.release().ok());
  REQUIRE(platform.state() == before);
}
