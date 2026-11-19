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
  REQUIRE(again.revoke(who->id).ok());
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
