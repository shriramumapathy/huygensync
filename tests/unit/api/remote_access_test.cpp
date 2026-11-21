// The phone remote's pairing and device tokens (P10).
#include "huysync/api/remote_access.hpp"

#include <catch2/catch_test_macros.hpp>

#include <map>

#include "huysync/api/api_server.hpp"
#include "huysync/util/fake_clock.hpp"
#include "huysync/util/sha256.hpp"

using namespace huysync;
using namespace std::chrono_literals;
using api::RemoteAccess;

namespace {

class MemoryRemotes final : public api::RemoteStore {
 public:
  std::vector<api::RemoteDevice> load() override { return saved; }
  Status save(const std::vector<api::RemoteDevice>& d) override {
    saved = d;
    ++saves;
    return ok_status();
  }
  std::vector<api::RemoteDevice> saved;
  int saves = 0;
};

// Deterministic "random" bytes: a counter.
RemoteAccess::Random counter() {
  auto n = std::make_shared<unsigned>(0);
  return [n](std::size_t bytes) {
    std::string out;
    for (std::size_t i = 0; i < bytes; ++i) out += static_cast<char>((*n)++ * 37U + 11U);
    return out;
  };
}

}  // namespace

TEST_CASE("remote_01_a_code_pairs_once_and_its_token_lets_in", "[api][remote]") {
  util::FakeClock clock;
  util::FakeWallClock wall{1'800'000'000};
  MemoryRemotes store;
  RemoteAccess r(clock, wall, &store, counter());
  const auto p = r.begin_pairing();
  REQUIRE(p.code.size() == RemoteAccess::kCodeLength);
  for (const char c : p.code)
    REQUIRE(std::string_view("23456789ABCDEFGHJKLMNPQRSTUVWXYZ").find(c) != std::string_view::npos);
  REQUIRE(r.pairing_left_s() > 299.0);
  // Typed in lower case with a dash: still the code.
  std::string typed = p.code.substr(0, 4) + "-" + p.code.substr(4);
  for (auto& c : typed) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  const auto token = r.pair(typed, "Pixel\x07 phone");
  REQUIRE(token.ok());
  REQUIRE(token->size() == 64);
  REQUIRE(r.pairing_left_s() == 0.0);  // once only
  REQUIRE(r.pair(p.code, "again").error().code == ErrorCode::kPermission);
  const auto who = r.authorise(*token);
  REQUIRE(who.has_value());
  REQUIRE(who->name == "Pixel phone");  // control characters dropped
  REQUIRE(who->paired_at == 1'800'000'000);
  REQUIRE_FALSE(r.authorise(std::string(64, '0')).has_value());
  REQUIRE_FALSE(r.authorise("short").has_value());
  // Only the digest is stored.
  REQUIRE(store.saved.size() == 1);
  REQUIRE(store.saved[0].token_hash == util::sha256_hex(*token));
  REQUIRE(store.saved[0].token_hash != *token);
  // It survives a restart, and revoking ends it.
  RemoteAccess again(clock, wall, &store, counter());
  REQUIRE(again.authorise(*token).has_value());
  const auto before = again.revision();
  REQUIRE(again.revoke(who->id).ok());
  REQUIRE(again.revision() == before + 1);  // open connections are checked again
  REQUIRE_FALSE(again.authorise(*token).has_value());
  REQUIRE(again.revoke(who->id).error().code == ErrorCode::kNotFound);
}

TEST_CASE("remote_02_codes_expire_and_guessing_ends_the_pairing", "[api][remote]") {
  util::FakeClock clock;
  util::FakeWallClock wall{0};
  RemoteAccess r(clock, wall, nullptr, counter());
  REQUIRE(r.pair("ANYTHING", "x").error().code == ErrorCode::kPermission);  // none open
  auto p = r.begin_pairing();
  clock.advance(RemoteAccess::kCodeLife + 1s);
  REQUIRE(r.pair(p.code, "late").error().code == ErrorCode::kPermission);
  p = r.begin_pairing();
  for (int i = 0; i < RemoteAccess::kMaxTries; ++i) REQUIRE_FALSE(r.pair("WRONGWRG", "guess").ok());
  REQUIRE(r.pair(p.code, "right but too late").error().code == ErrorCode::kPermission);
  // A new code replaces the old one.
  const auto first = r.begin_pairing();
  const auto second = r.begin_pairing();
  REQUIRE(first.code != second.code);
  REQUIRE_FALSE(r.pair(first.code, "x").ok());
}

TEST_CASE("remote_03_paired_devices_may_not_do_what_only_this_computer_should", "[api][remote]") {
  for (const char* m : {"engine.shutdown", "config.set", "ownership.takeover", "ownership.release",
                        "remote.pair", "remote.revoke", "zone.remove"}) {
    INFO(m);
    REQUIRE(api::restricted_method(m));
  }
  for (const char* m : {"group.set_volume", "output.mute", "scene.apply", "state.get", "remote.status"}) {
    INFO(m);
    REQUIRE_FALSE(api::restricted_method(m));
  }
}

TEST_CASE("guest_01_a_guest_link_carries_its_scope_and_ends_when_its_time_is_up", "[api][remote][guest]") {
  util::FakeClock clock;
  util::FakeWallClock wall{1'800'000'000};
  MemoryRemotes store;
  RemoteAccess r(clock, wall, &store, counter());
  const auto listener = r.invite("listener:bluealsa:AA:BB:CC:DD:EE:01", "Anna", 2h);
  REQUIRE(listener.ok());
  REQUIRE(listener->first.size() == 64);
  REQUIRE(r.authorise(listener->first)->scope == "listener:bluealsa:AA:BB:CC:DD:EE:01");
  REQUIRE(store.saved.back().expires_at == 1'800'000'000 + 7200);
  const auto forever = r.invite("speaker", "Kitchen phone", Duration::zero());
  REQUIRE(r.authorise(forever->first)->expires_at == 0);
  wall.set(1'800'000'000 + 7200);
  REQUIRE_FALSE(r.authorise(listener->first).has_value());  // time is up
  REQUIRE(r.authorise(forever->first).has_value());
  // Only listeners and speakers; never longer than two days.
  REQUIRE(r.invite("", "x", 1h).error().code == ErrorCode::kInvalidArgument);
  REQUIRE(r.invite("admin", "x", 1h).error().code == ErrorCode::kInvalidArgument);
  REQUIRE(r.invite("listener:", "x", 1h).error().code == ErrorCode::kInvalidArgument);
  REQUIRE(r.invite("speaker", "x", 49h).error().code == ErrorCode::kOutOfRange);
  // A stored scope this build does not know lets nobody in.
  MemoryRemotes odd;
  odd.saved.push_back({"1234abcd", "odd", util::sha256_hex(std::string(64, 'a')), 0, "root", 0});
  RemoteAccess r2(clock, wall, &odd, counter());
  REQUIRE_FALSE(r2.authorise(std::string(64, 'a')).has_value());
}

TEST_CASE("guest_02_a_listener_changes_only_their_own_output_and_a_speaker_nothing", "[api][remote][guest]") {
  const auto listener = *api::parse_scope("listener:hp-1");
  const api::Json own{{"id", "hp-1"}, {"gain", 0.5}};
  const api::Json other{{"id", "hp-2"}, {"gain", 0.5}};
  for (const char* m : {"state.get", "telemetry.subscribe", "eq.presets", "hearing.list"})
    REQUIRE(api::grant_allows(listener, m, api::Json::object()));
  for (const char* m :
       {"output.set_gain", "output.mute", "output.set_eq_preset", "output.set_hearing", "hearing.tone"}) {
    REQUIRE(api::grant_allows(listener, m, own));
    REQUIRE_FALSE(api::grant_allows(listener, m, other));
  }
  for (const char* m : {"group.set_volume", "output.set_trim", "group.remove", "scene.apply", "hearing.save",
                        "source.select"})
    REQUIRE_FALSE(api::grant_allows(listener, m, own));
  const auto speaker = *api::parse_scope("speaker");
  REQUIRE(api::grant_allows(speaker, "state.get", api::Json::object()));
  REQUIRE_FALSE(api::grant_allows(speaker, "output.set_gain", own));
  REQUIRE(api::grant_allows(*api::parse_scope(""), "group.set_volume", api::Json::object()));
  REQUIRE_FALSE(api::parse_scope("listener:bad id").has_value());
}
