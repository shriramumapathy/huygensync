#include "huysync/api/shortcuts.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using namespace huysync::api;

TEST_CASE("shortcuts start at their defaults in each interface", "[api][shortcuts]") {
  ShortcutTable t;
  REQUIRE(t.key(ShortcutUi::kWeb, "night") == "n");
  REQUIRE(t.key(ShortcutUi::kTui, "dialogue") == "D");
  REQUIRE(t.key(ShortcutUi::kTui, "volume_up").empty());  // not in the terminal UI
  REQUIRE(t.key(ShortcutUi::kWeb, "nonsense").empty());
  REQUIRE(t.action_for(ShortcutUi::kWeb, "=") == "volume_up");
  REQUIRE_FALSE(t.action_for(ShortcutUi::kWeb, "Q").has_value());
}

TEST_CASE("a shortcut can move to a free key, never to one taken or kept by the interface",
          "[api][shortcuts]") {
  ShortcutTable t;
  REQUIRE(t.set(ShortcutUi::kWeb, "night", "N").ok());
  REQUIRE(t.key(ShortcutUi::kWeb, "night") == "N");
  REQUIRE(t.key(ShortcutUi::kTui, "night") == "n");  // the other interface is untouched
  const auto taken = t.set(ShortcutUi::kWeb, "mono", "N");
  REQUIRE(taken.error().code == ErrorCode::kAlreadyExists);
  REQUIRE(taken.error().message.find("night") != std::string::npos);
  REQUIRE(t.set(ShortcutUi::kWeb, "mono", "3").error().code == ErrorCode::kInvalidArgument);  // a section key
  REQUIRE(t.set(ShortcutUi::kTui, "mono", "q").error().code == ErrorCode::kInvalidArgument);  // quit
  REQUIRE(t.set(ShortcutUi::kTui, "mono", "ab").error().code == ErrorCode::kInvalidArgument);
  REQUIRE(t.set(ShortcutUi::kTui, "mono", " ").error().code == ErrorCode::kInvalidArgument);
  REQUIRE(t.set(ShortcutUi::kTui, "volume_up", "+").error().code == ErrorCode::kNotFound);
  // Back to its default key: no override is kept.
  REQUIRE(t.set(ShortcutUi::kWeb, "night", "n").ok());
  REQUIRE(t.to_flat().at("web_night") == "n");
}

TEST_CASE("the shortcut table round-trips through its stored form", "[api][shortcuts]") {
  ShortcutTable t;
  REQUIRE(t.set(ShortcutUi::kWeb, "sleep", "S").ok());
  REQUIRE(t.set(ShortcutUi::kTui, "loudness", "L").ok());
  ShortcutTable back;
  back.from_flat(t.to_flat());
  REQUIRE(back.key(ShortcutUi::kWeb, "sleep") == "S");
  REQUIRE(back.key(ShortcutUi::kTui, "loudness") == "L");
  // A stored table with a clash or an unusable key keeps the defaults for those.
  back.from_flat({{"web_night", "z"}, {"tui_mono", "q"}, {"bad", "x"}, {"web_unknown", "y"}});
  REQUIRE(back.key(ShortcutUi::kTui, "mono") == "M");
  back.reset(ShortcutUi::kWeb);
  REQUIRE(back.key(ShortcutUi::kWeb, "sleep") == "z");
}
