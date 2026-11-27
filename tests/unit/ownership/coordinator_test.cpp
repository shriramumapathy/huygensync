#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "huysync/ownership/ownership_coordinator.hpp"

#include "fake/fake_takeover.hpp"
#include "support/memory_store.hpp"

using namespace huysync;
using namespace huysync::ownership;
using backends::fake::FakeTakeoverPlatform;
using Holder = FakeTakeoverPlatform::Holder;
using ConfigFile = FakeTakeoverPlatform::ConfigFile;
using device::OwnershipState;

namespace {

// Checks, at every apply(), that the action about to be made is already the last entry on "disk".
class RecordChecker final : public TakeoverPlatform {
 public:
  RecordChecker(TakeoverPlatform& inner, test::MemoryStore& store) : inner_(inner), store_(store) {}
  Result<Survey> survey() override { return inner_.survey(); }
  Status apply(const Action& a) override {
    const auto text = store_.read(kJournalKey);
    const auto recorded = text ? parse_journal(*text) : Result<std::vector<Action>>(text.error());
    if (!recorded || recorded->empty() || !(recorded->back() == a)) ++unrecorded;
    ++applied;
    return inner_.apply(a);
  }
  Status undo(const Action& a) override { return inner_.undo(a); }
  Status route_jack(const std::string& card, device::JackRoute r) override {
    return inner_.route_jack(card, r);
  }
  int applied = 0;
  int unrecorded = 0;

 private:
  TakeoverPlatform& inner_;
  test::MemoryStore& store_;
};

bool contains(const std::vector<std::string>& v, std::string_view needle) {
  return std::any_of(v.begin(), v.end(),
                     [&](const std::string& s) { return s.find(needle) != std::string::npos; });
}

}  // namespace

TEST_CASE("ownership_01_every_action_is_recorded_before_it_is_made", "[ownership]") {
  FakeTakeoverPlatform platform;
  test::MemoryStore store;
  RecordChecker checker(platform, store);
  OwnershipCoordinator own(checker, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(checker.applied == 9);  // 2 cards, 2 remembered, session, service, 2 attached, 1 mixer
  REQUIRE(checker.unrecorded == 0);
}

TEST_CASE("ownership_02_takeover_follows_the_documented_order", "[ownership]") {
  FakeTakeoverPlatform platform;
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.status().state == OwnershipState::kReleased);
  REQUIRE(own.take_over().ok());
  const std::vector<std::string> expected{
      "apply reserve_card 0",
      "apply reserve_card 1",
      "apply remember_speaker AA:BB:CC:DD:EE:01",
      "apply remember_speaker AA:BB:CC:DD:EE:02",
      "apply disable_session_bluetooth",
      "apply start_bluetooth_audio",
      "apply attach_speaker AA:BB:CC:DD:EE:01",
      "apply attach_speaker AA:BB:CC:DD:EE:02",
      "apply prepare_mixer 0",
  };
  REQUIRE(platform.log() == expected);
  const auto& s = platform.state();
  REQUIRE(s.cards.at("0") == Holder::kDaemon);
  REQUIRE(s.cards.at("1") == Holder::kDaemon);
  REQUIRE(s.speakers.at("AA:BB:CC:DD:EE:01") == Holder::kDaemon);
  REQUIRE(s.speakers.at("AA:BB:CC:DD:EE:02") == Holder::kDaemon);
  REQUIRE_FALSE(s.session_bluetooth);
  REQUIRE(s.service_running);
  REQUIRE(s.mixers.at("0") == backends::fake::kPreparedMixer);

  const auto st = own.status();
  REQUIRE(st.state == OwnershipState::kOwned);
  REQUIRE(st.problems.empty());
  REQUIRE(st.held.size() == 7);  // each speaker once
  REQUIRE(contains(st.held, "mixer of sound card 0"));
  REQUIRE(contains(st.held, "sound card 0"));
  REQUIRE(contains(st.held, "speaker AA:BB:CC:DD:EE:02"));

  // Idempotent: a second takeover changes nothing.
  REQUIRE(own.take_over().ok());
  REQUIRE(platform.log() == expected);
}

TEST_CASE("ownership_03_release_is_the_record_backwards_and_restores_everything", "[ownership]") {
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  const auto taken = platform.log().size();
  REQUIRE(own.release().ok());
  const std::vector<std::string> undone(platform.log().begin() + static_cast<std::ptrdiff_t>(taken),
                                        platform.log().end());
  REQUIRE(undone == std::vector<std::string>{
                        "undo prepare_mixer 0",
                        "undo attach_speaker AA:BB:CC:DD:EE:02",
                        "undo attach_speaker AA:BB:CC:DD:EE:01",
                        "undo start_bluetooth_audio",
                        "undo disable_session_bluetooth",
                        "undo remember_speaker AA:BB:CC:DD:EE:02",
                        "undo remember_speaker AA:BB:CC:DD:EE:01",
                        "undo reserve_card 1",
                        "undo reserve_card 0",
                    });
  REQUIRE(platform.state() == before);
  REQUIRE(store.docs.empty());  // no record left behind
  REQUIRE(own.status().state == OwnershipState::kReleased);
  REQUIRE(own.status().held.empty());

  // Releasing again does nothing.
  const auto calls = platform.log().size();
  REQUIRE(own.release().ok());
  REQUIRE(platform.log().size() == calls);
}

TEST_CASE("ownership_04_a_foreign_configuration_file_is_never_touched", "[ownership]") {
  FakeTakeoverPlatform platform;
  platform.state().config = ConfigFile::kForeign;
  const auto before = platform.state();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  // Bluetooth is refused as a whole and left with the desktop; the cards are still taken.
  REQUIRE(platform.state().config == ConfigFile::kForeign);
  REQUIRE(platform.state().session_bluetooth);
  REQUIRE_FALSE(platform.state().service_running);
  REQUIRE(platform.state().speakers == before.speakers);
  REQUIRE(platform.state().cards.at("0") == Holder::kDaemon);
  REQUIRE(contains(own.status().problems, "did not write"));
  REQUIRE(own.status().state == OwnershipState::kOwned);
  REQUIRE(own.release().ok());
  REQUIRE(platform.state() == before);
}

TEST_CASE("ownership_05_a_failed_bluetooth_step_puts_bluetooth_back", "[ownership]") {
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  platform.fail_apply(ActionKind::kStartBluetoothAudio, "not allowed to start the service");
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  auto bluetooth_only = platform.state();
  bluetooth_only.cards = before.cards;
  bluetooth_only.mixers = before.mixers;  // the cards are still held, and their mixers set
  bluetooth_only.jacks = before.jacks;
  REQUIRE(bluetooth_only == before);  // session manager has Bluetooth again, speakers are back on it
  REQUIRE(platform.state().cards.at("1") == Holder::kDaemon);
  REQUIRE(contains(own.status().problems, "not allowed to start the service"));
  REQUIRE_FALSE(contains(own.status().held, "Bluetooth"));
  REQUIRE(own.release().ok());
  REQUIRE(platform.state() == before);
  REQUIRE(store.docs.empty());
}

TEST_CASE("ownership_06_missing_bluetooth_audio_is_reported_and_nothing_bluetooth_changes", "[ownership]") {
  FakeTakeoverPlatform platform;
  platform.state().service_installed = false;
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(platform.log() ==
          std::vector<std::string>{"apply reserve_card 0", "apply reserve_card 1", "apply prepare_mixer 0"});
  REQUIRE(contains(own.status().problems, "not installed"));
}

TEST_CASE("ownership_07_a_service_somebody_else_started_is_not_stopped", "[ownership]") {
  FakeTakeoverPlatform platform;
  platform.state().service_running = true;
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(platform.state().speakers.at("AA:BB:CC:DD:EE:01") == Holder::kDaemon);
  REQUIRE(own.release().ok());
  REQUIRE(platform.state().service_running);
  for (const auto& line : platform.log()) REQUIRE(line.find("start_bluetooth_audio") == std::string::npos);
  REQUIRE(platform.state().session_bluetooth);
  REQUIRE(platform.state().speakers.at("AA:BB:CC:DD:EE:01") == Holder::kDesktop);
}

TEST_CASE("ownership_08_a_card_that_cannot_be_reserved_is_skipped", "[ownership]") {
  FakeTakeoverPlatform platform;
  platform.fail_apply(ActionKind::kReserveCard, "held by another program");
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(platform.state().cards.at("0") == Holder::kDesktop);
  REQUIRE(platform.state().cards.at("1") == Holder::kDaemon);
  REQUIRE(contains(own.status().problems, "sound card 0 was not taken over: held by another program"));
  REQUIRE_FALSE(contains(own.status().held, "sound card 0"));
}

TEST_CASE("ownership_09_what_cannot_be_given_back_stays_recorded_and_is_retried", "[ownership]") {
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  platform.fail_undo(ActionKind::kStartBluetoothAudio, "not allowed to stop the service");
  const auto s = own.release();
  REQUIRE_FALSE(s.ok());
  REQUIRE(contains(own.status().problems, "not allowed to stop the service"));
  // Everything else was given back; exactly the failed action is still on record.
  const auto left = parse_journal(store.docs.at(kJournalKey));
  REQUIRE(left.ok());
  REQUIRE(*left == std::vector<Action>{{ActionKind::kStartBluetoothAudio, {}}});
  REQUIRE(platform.state().cards == before.cards);
  REQUIRE(own.release().ok());
  REQUIRE(store.docs.empty());
  REQUIRE_FALSE(platform.state().service_running);
}

TEST_CASE("ownership_21_a_speaker_that_does_not_reconnect_never_blocks_release_or_the_next_takeover",
          "[ownership]") {
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  test::MemoryStore store;
  {
    OwnershipCoordinator own(platform, store);
    REQUIRE(own.take_over().ok());
    // The speaker has been switched off: every reconnect fails from now on.
    platform.fail_undo(ActionKind::kRememberSpeaker, "br-connection-page-timeout", 1000);
    REQUIRE(own.release().ok());
    REQUIRE(contains(own.status().problems, "did not reconnect to the desktop (br-connection-page-timeout)"));
    REQUIRE(store.docs.empty());  // nothing is kept to fail again
    REQUIRE(platform.state().cards == before.cards);
    REQUIRE(platform.state().session_bluetooth);
    REQUIRE_FALSE(platform.state().service_running);
    REQUIRE(own.take_over().ok());
    REQUIRE(own.status().state == device::OwnershipState::kOwned);
  }
  // The same after a kill: the next process restores what it can and then takes over.
  OwnershipCoordinator next(platform, store);
  REQUIRE(next.take_over().ok());
  REQUIRE(next.status().state == device::OwnershipState::kOwned);
  REQUIRE(next.release().ok());
  REQUIRE(store.docs.empty());
}

TEST_CASE("ownership_10_nothing_is_changed_when_it_cannot_be_recorded", "[ownership]") {
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  test::MemoryStore store;
  store.fail_writes = true;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(platform.apply_count() == 0);
  REQUIRE(platform.state() == before);
  REQUIRE(own.status().state == OwnershipState::kReleased);
  REQUIRE(contains(own.status().problems, "disk full"));
  // Once the disk works again, a new takeover goes through.
  store.fail_writes = false;
  REQUIRE(own.take_over().ok());
  REQUIRE(own.status().state == OwnershipState::kOwned);
}

TEST_CASE("ownership_11_a_damaged_record_is_set_aside_and_never_acted_on", "[ownership]") {
  for (const char* bad : {
           "not json",
           R"({"version":2,"actions":[]})",
           R"({"version":1,"actions":[{"kind":"format_disk","target":""}]})",
           R"({"version":1,"actions":[{"kind":"reserve_card","target":"0; rm -rf"}]})",
           R"({"version":1,"actions":[{"kind":"attach_speaker","target":"../../etc"}]})",
           R"({"version":1,"actions":[{"kind":"start_bluetooth_audio","target":"x"}]})",
       }) {
    FakeTakeoverPlatform platform;
    const auto before = platform.state();
    test::MemoryStore store;
    store.docs[kJournalKey] = bad;
    OwnershipCoordinator own(platform, store);
    const auto s = own.release();
    REQUIRE_FALSE(s.ok());
    REQUIRE(s.error().code == ErrorCode::kCorrupt);
    REQUIRE(platform.log().empty());
    REQUIRE(platform.state() == before);
    REQUIRE(store.docs.contains(std::string(kJournalKey) + ".corrupt"));
    REQUIRE_FALSE(store.docs.contains(kJournalKey));
  }
}

TEST_CASE("ownership_12_a_survey_failure_changes_nothing", "[ownership]") {
  FakeTakeoverPlatform platform;
  platform.fail_survey("no session bus");
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE_FALSE(own.take_over().ok());
  REQUIRE(platform.apply_count() == 0);
  REQUIRE(store.docs.empty());
  REQUIRE(contains(own.status().problems, "no session bus"));
}

TEST_CASE("takeover record round-trips and validates its targets", "[ownership]") {
  const std::vector<Action> actions{{ActionKind::kReserveCard, "12"},
                                    {ActionKind::kRememberSpeaker, "AA:BB:CC:DD:EE:01"},
                                    {ActionKind::kDisableSessionBluetooth, {}},
                                    {ActionKind::kStartBluetoothAudio, {}},
                                    {ActionKind::kAttachSpeaker, "AA:BB:CC:DD:EE:01"},
                                    {ActionKind::kPrepareMixer, "0", "Master:0:ps=0|Capture:0:cv=63,63"}};
  const auto back = parse_journal(serialize_journal(actions));
  REQUIRE(back.ok());
  REQUIRE(*back == actions);
  REQUIRE(parse_journal(serialize_journal({})).ok());
  for (const auto& a : actions) REQUIRE(action_kind_from_string(to_string(a.kind)) == a.kind);
  REQUIRE_FALSE(is_valid_action({ActionKind::kReserveCard, ""}));
  REQUIRE_FALSE(is_valid_action({ActionKind::kReserveCard, "1234"}));
  REQUIRE_FALSE(is_valid_action({ActionKind::kReserveCard, "-1"}));
  REQUIRE_FALSE(is_valid_action({ActionKind::kAttachSpeaker, "AA:BB"}));
  REQUIRE_FALSE(is_valid_action({ActionKind::kDisableSessionBluetooth, "x"}));
  REQUIRE_FALSE(is_valid_action({ActionKind::kReserveCard, "0", "detail"}));  // only a mixer has a detail
  REQUIRE_FALSE(is_valid_action({ActionKind::kPrepareMixer, "0", ""}));
  REQUIRE_FALSE(is_valid_action({ActionKind::kPrepareMixer, "x", "Master:0:ps=0"}));
  REQUIRE_FALSE(is_valid_action({ActionKind::kPrepareMixer, "0", "Master\"; rm"}));
  REQUIRE_FALSE(is_valid_action({ActionKind::kPrepareMixer, "0", std::string(kMaxActionDetail + 1, 'a')}));

  test::MemoryStore store;
  Journal journal(store);
  REQUIRE_FALSE(journal.push({ActionKind::kReserveCard, "x"}).ok());
  REQUIRE(store.docs.empty());
}

TEST_CASE("ownership_18_the_mixer_is_set_last_and_put_back_as_it_was_found", "[ownership]") {
  FakeTakeoverPlatform platform;
  platform.state().mixers = {{"0", "Master=on Capture=100"}, {"1", "Master=on"}};
  const auto before = platform.state();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(platform.log().back() == "apply prepare_mixer 1");
  REQUIRE(platform.state().mixers.at("0") == backends::fake::kPreparedMixer);
  // What was found is in the record, so a later process can put it back too.
  const auto recorded = parse_journal(*store.read(kJournalKey));
  REQUIRE(recorded.ok());
  REQUIRE(recorded->back() == Action{ActionKind::kPrepareMixer, "1", "Master=on"});
  REQUIRE(own.release().ok());
  REQUIRE(platform.state() == before);
}

TEST_CASE("ownership_19_a_mixer_is_touched_only_on_a_card_that_was_taken", "[ownership]") {
  FakeTakeoverPlatform platform;
  platform.fail_apply(ActionKind::kReserveCard, "the card is busy");  // card 0 stays with the desktop
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(platform.state().mixers.at("0") == "Master=off");
  REQUIRE_FALSE(contains(platform.log(), "prepare_mixer"));
}

TEST_CASE("ownership_20_a_mixer_that_cannot_be_set_is_reported_and_nothing_else_is_lost", "[ownership]") {
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  platform.fail_apply(ActionKind::kPrepareMixer, "no such control");
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(own.status().state == OwnershipState::kOwned);
  REQUIRE(contains(own.status().problems, "mixer of sound card 0"));
  REQUIRE(platform.state().cards.at("0") == Holder::kDaemon);
  REQUIRE(own.release().ok());
  REQUIRE(platform.state() == before);
}

TEST_CASE("ownership_22_the_jack_route_is_applied_at_takeover_and_when_changed", "[ownership]") {
  using device::JackRoute;
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  // Chosen while released: kept, nothing touched yet.
  REQUIRE(own.set_jack_route(JackRoute::kHeadphones).ok());
  REQUIRE(platform.state().jacks.empty());
  REQUIRE(own.status().jack_route == JackRoute::kHeadphones);
  REQUIRE(own.take_over().ok());
  REQUIRE(platform.state().jacks.at("0") == JackRoute::kHeadphones);
  REQUIRE(own.set_jack_route(JackRoute::kSpeakers).ok());
  REQUIRE(platform.state().jacks.at("0") == JackRoute::kSpeakers);
  REQUIRE(own.status().jack_route == JackRoute::kSpeakers);
  // Release puts the card back as it was found, whatever the route.
  REQUIRE(own.release().ok());
  REQUIRE(platform.state() == before);
}

TEST_CASE("ownership_23_a_jack_that_cannot_be_switched_is_reported_and_the_rest_stays", "[ownership]") {
  using device::JackRoute;
  FakeTakeoverPlatform platform;
  platform.state().service_installed = false;  // a takeover problem that must survive a switch
  const auto before = platform.state();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  REQUIRE(own.status().problems.size() == 1);
  platform.fail_route("the codec refused");
  REQUIRE_FALSE(own.set_jack_route(JackRoute::kBoth).ok());
  REQUIRE(own.status().jack_route == JackRoute::kBoth);
  REQUIRE(own.status().problems.size() == 2);
  REQUIRE(contains(own.status().problems, "the jack of sound card 0 was not switched to both"));
  // Switching again replaces the earlier jack report and keeps the takeover's.
  platform.fail_route("");
  REQUIRE(own.set_jack_route(JackRoute::kAuto).ok());
  REQUIRE(own.status().problems.size() == 1);
  REQUIRE_FALSE(contains(own.status().problems, "jack"));
  REQUIRE(own.release().ok());
  REQUIRE(platform.state() == before);
}

TEST_CASE("ownership_24_a_mixer_left_changed_is_put_back_once_the_card_is_taken_again", "[ownership]") {
  // Seen on real hardware (2026-11-24): with independent headphones a codec refuses to change
  // "Independent HP" while a stream is open. One release failed on it, the desktop took the card back
  // and played on it, and every later start gave up because the old record could not be undone.
  FakeTakeoverPlatform platform;
  platform.state().busy_while_desktop_plays = {"0"};
  const auto before = platform.state();
  test::MemoryStore store;
  {
    OwnershipCoordinator first(platform, store);
    REQUIRE(first.take_over().ok());
    platform.fail_undo(ActionKind::kPrepareMixer, "Device or resource busy");
    REQUIRE_FALSE(first.release().ok());
  }
  REQUIRE(platform.state().cards.at("0") == Holder::kDesktop);
  REQUIRE(platform.state().mixers.at("0") == backends::fake::kPreparedMixer);

  OwnershipCoordinator next(platform, store);
  REQUIRE(next.take_over().ok());
  REQUIRE(next.status().state == OwnershipState::kOwned);
  REQUIRE(next.status().problems.empty());
  // The mixer went back while the card was ours, then was prepared again; the new record holds the
  // desktop's settings, so a release now leaves the desktop exactly as it was.
  REQUIRE(platform.state().mixers.at("0") == backends::fake::kPreparedMixer);
  REQUIRE(next.release().ok());
  REQUIRE(platform.state() == before);
}

TEST_CASE("ownership_25_a_leftover_mixer_that_still_cannot_go_back_keeps_its_record", "[ownership]") {
  FakeTakeoverPlatform platform;
  const auto before = platform.state();
  test::MemoryStore store;
  {
    OwnershipCoordinator first(platform, store);
    REQUIRE(first.take_over().ok());
    platform.fail_undo(ActionKind::kPrepareMixer, "Device or resource busy");
    REQUIRE_FALSE(first.release().ok());
  }
  // Busy at start and still busy once the card is held: the rest is taken over, the old record (the
  // desktop's settings) stays and is not overwritten by what the card shows now.
  platform.fail_undo(ActionKind::kPrepareMixer, "Device or resource busy", 2);
  OwnershipCoordinator next(platform, store);
  REQUIRE(next.take_over().ok());
  REQUIRE(next.status().state == OwnershipState::kOwned);
  REQUIRE(contains(next.status().problems, "could not give back"));
  REQUIRE(next.release().ok());
  REQUIRE(platform.state() == before);
}

namespace {
// A Windows-like desktop: no sound cards to reserve, Bluetooth left to the system, and a spare output the
// desktop's default can move to.
FakeTakeoverPlatform windows_like() {
  FakeTakeoverPlatform p;
  p.state().cards.clear();
  p.state().mixers.clear();
  p.state().speakers.clear();
  p.state().manages_bluetooth = false;
  p.state().default_output = "{0.0.0.00000000}.{aaaaaaaa-0000-0000-0000-000000000001}";
  p.state().spare_output = "{0.0.0.00000000}.{bbbbbbbb-0000-0000-0000-000000000002}";
  return p;
}
}  // namespace

TEST_CASE("w4_01_windows_the_desktops_sound_moves_to_a_spare_output_and_comes_back", "[ownership][windows]") {
  FakeTakeoverPlatform platform = windows_like();
  const auto before = platform.state();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  CHECK(platform.state().default_output == before.spare_output);
  // Only the redirect: no Bluetooth steps on a system that keeps its own Bluetooth.
  REQUIRE(platform.log() == std::vector<std::string>{"apply redirect_default_output " + before.spare_output});
  REQUIRE(own.release().ok());
  CHECK(platform.state() == before);
}

TEST_CASE("w4_02_windows_a_kill_after_the_redirect_is_put_right_by_the_next_start", "[ownership][windows]") {
  for (const auto point :
       {FakeTakeoverPlatform::KillPoint::kBeforeEffect, FakeTakeoverPlatform::KillPoint::kAfterEffect}) {
    FakeTakeoverPlatform platform = windows_like();
    const auto before = platform.state();
    test::MemoryStore store;
    platform.kill_at(0, point);
    {
      OwnershipCoordinator dying(platform, store);
      REQUIRE_THROWS_AS(dying.take_over(), backends::fake::SimulatedKill);
    }
    platform.process_died();
    OwnershipCoordinator next(platform, store);
    REQUIRE(next.release().ok());
    CHECK(platform.state() == before);
  }
}

TEST_CASE("w4_03_windows_a_default_chosen_since_is_not_overridden", "[ownership][windows]") {
  FakeTakeoverPlatform platform = windows_like();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  platform.state().default_output = "{0.0.0.00000000}.{cccccccc-0000-0000-0000-000000000003}";  // the person
  REQUIRE(own.release().ok());
  CHECK(platform.state().default_output == "{0.0.0.00000000}.{cccccccc-0000-0000-0000-000000000003}");
}

TEST_CASE("w4_04_a_redirect_names_two_different_endpoints_and_nothing_else", "[ownership][windows]") {
  const std::string a = "{0.0.0.00000000}.{aaaaaaaa-0000-0000-0000-000000000001}";
  const std::string b = "{0.0.0.00000000}.{bbbbbbbb-0000-0000-0000-000000000002}";
  CHECK(is_valid_action({ActionKind::kRedirectDefaultOutput, b, a}));
  CHECK_FALSE(is_valid_action({ActionKind::kRedirectDefaultOutput, a, a}));
  CHECK_FALSE(is_valid_action({ActionKind::kRedirectDefaultOutput, b, ""}));
  CHECK_FALSE(is_valid_action({ActionKind::kRedirectDefaultOutput, "x; rm -rf /", a}));
  CHECK_FALSE(is_valid_action({ActionKind::kRedirectDefaultOutput, std::string(300, 'a'), a}));
  CHECK(describe({ActionKind::kRedirectDefaultOutput, b, a}).find("default output") != std::string::npos);
  CHECK(action_kind_from_string("redirect_default_output") == ActionKind::kRedirectDefaultOutput);
}

TEST_CASE("w4_05_a_linux_desktop_never_redirects", "[ownership]") {
  FakeTakeoverPlatform platform;  // no spare output
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  CHECK_FALSE(contains(platform.log(), "redirect"));
}

TEST_CASE("w4_08_windows_without_a_silent_spare_the_default_stays_and_says_why", "[ownership][windows]") {
  FakeTakeoverPlatform platform = windows_like();
  platform.state().spare_output.clear();
  platform.state().redirect_problem = "no virtual audio cable: install VB-CABLE";
  const auto before = platform.state();
  test::MemoryStore store;
  OwnershipCoordinator own(platform, store);
  REQUIRE(own.take_over().ok());
  CHECK(platform.state().default_output == before.default_output);  // nothing plays out of step
  CHECK(platform.log().empty());
  CHECK(contains(own.status().problems, "VB-CABLE"));
}
