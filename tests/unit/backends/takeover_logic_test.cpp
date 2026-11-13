#include "linux_ownership/takeover_logic.hpp"

#include <catch2/catch_test_macros.hpp>

#include "support/temp_dir.hpp"

using namespace huysync;
using namespace huysync::backends::linux_ownership;

TEST_CASE("reservation names are built from card indices only", "[ownership][backends]") {
  REQUIRE(reserve_bus_name("0") == "org.freedesktop.ReserveDevice1.Audio0");
  REQUIRE(reserve_object_path("12") == "/org/freedesktop/ReserveDevice1/Audio12");
  for (const char* bad : {"", "a", "0.x", "1/2", "1234", "-1", " 1"}) {
    REQUIRE(reserve_bus_name(bad).empty());
    REQUIRE(reserve_object_path(bad).empty());
  }
}

TEST_CASE("the card list is read from the kernel's text", "[ownership][backends]") {
  const char* text =
      " 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n"
      "                      HDA Intel PCH at 0xf7f10000 irq 33\n"
      " 2 [Device         ]: USB-Audio - USB Audio Device\n"
      "                      Generic USB Audio Device at usb-0000:00:14.0-2, full speed\n"
      "12 [Dummy          ]: Dummy - Dummy\n"
      "x9 [Bogus          ]: not a card\n"
      " 2 [Device         ]: listed twice\n";
  REQUIRE(parse_card_list(text) == std::vector<std::string>{"0", "2", "12"});
  REQUIRE(parse_card_list("--- no soundcards ---\n").empty());
  REQUIRE(parse_card_list("").empty());
}

TEST_CASE("the session configuration carries our marker and switches Bluetooth off",
          "[ownership][backends]") {
  const std::string text = session_config_text();
  REQUIRE(is_our_session_config(text));
  REQUIRE(text.find("monitor.bluez = disabled") != std::string::npos);
  REQUIRE_FALSE(is_our_session_config("wireplumber.profiles = { main = { monitor.bluez = disabled } }\n"));
  REQUIRE_FALSE(is_our_session_config(""));
}

TEST_CASE("ownership_15_only_our_own_configuration_file_is_written_or_removed", "[ownership][backends]") {
  test::TempDir tmp;
  const auto fs = config::make_std_filesystem();
  const auto dir = tmp.path() / "wireplumber" / "wireplumber.conf.d";
  SessionConfigFile file(*fs, dir);

  // Removing before anything was written (undo after a kill before the action) is not an error.
  REQUIRE(file.remove().ok());
  REQUIRE_FALSE(fs->exists(file.path()));

  REQUIRE(file.install().ok());
  REQUIRE(is_our_session_config(*fs->read(file.path())));
  REQUIRE(file.install().ok());         // ours already (left by a killed daemon): written again, not refused
  REQUIRE(fs->list(dir)->size() == 1);  // no temporary file left behind
  REQUIRE(file.remove().ok());
  REQUIRE_FALSE(fs->exists(file.path()));

  // A file of that name that somebody else wrote is neither replaced nor deleted.
  const std::string foreign = "# mine\nwireplumber.profiles = {}\n";
  REQUIRE(fs->write(file.path(), foreign).ok());
  const auto refused = file.install();
  REQUIRE_FALSE(refused.ok());
  REQUIRE(refused.error().code == ErrorCode::kAlreadyExists);
  REQUIRE(*fs->read(file.path()) == foreign);
  REQUIRE(file.remove().ok());
  REQUIRE(*fs->read(file.path()) == foreign);
}

TEST_CASE("a refused unit operation says what to install", "[ownership][backends]") {
  const auto denied = explain_unit_error("bluealsa.service",
                                         "org.freedesktop.DBus.Error.InteractiveAuthorizationRequired", "x");
  REQUIRE(denied.find("polkit") != std::string::npos);
  REQUIRE(denied.find("bluealsa.service") != std::string::npos);
  REQUIRE(explain_unit_error("bluealsa.service", "org.freedesktop.systemd1.NoSuchUnit", "")
              .find("not installed") != std::string::npos);
  // Whatever the bus sent is cut to a bounded length.
  REQUIRE(explain_unit_error("u.service", "other", std::string(5000, 'x')).size() < 300);
}
