// The ReserveDevice1 hand-over against a private D-Bus daemon started for this test in a temporary
// directory. The desktop's own buses are never contacted. Skipped where dbus-daemon is not installed.
#include "linux_ownership/card_reservation.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <climits>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

#include "linux_ownership/takeover_logic.hpp"
#include "support/temp_dir.hpp"

extern char** environ;

using namespace huysync;
using namespace huysync::backends::linux_ownership;

namespace {

constexpr const char* kDbusDaemon = "/usr/bin/dbus-daemon";

// A bus of our own: dbus-daemon listening on a socket in a temporary directory.
class PrivateBus {
 public:
  PrivateBus() {
    int out[2];
    REQUIRE(::pipe(out) == 0);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, out[1], 1);
    posix_spawn_file_actions_addclose(&fa, out[0]);
    // Its complaints go to a file, so a failure to start says why.
    const std::string err = (dir_.path() / "dbus.err").string();
    posix_spawn_file_actions_addopen(&fa, 2, err.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    const std::string listen = "--address=unix:path=" + (dir_.path() / "bus").string();
    std::vector<std::string> argv_s{kDbusDaemon,   "--session",         "--nofork",
                                    "--nopidfile", "--print-address=1", listen};
    std::vector<char*> argv;
    for (auto& a : argv_s) argv.push_back(a.data());
    argv.push_back(nullptr);
    REQUIRE(posix_spawn(&pid_, kDbusDaemon, &fa, nullptr, argv.data(), environ) == 0);
    posix_spawn_file_actions_destroy(&fa);
    ::close(out[1]);
    // The daemon prints its address once it is listening: that line is the "ready" signal.
    char c = 0;
    pollfd p{out[0], POLLIN, 0};
    while (::poll(&p, 1, 10'000) > 0 && ::read(out[0], &c, 1) == 1 && c != '\n') address_ += c;
    ::close(out[0]);
    if (!address_.starts_with("unix:path=")) {
      // Seen once in a gate run (2026-11-18) and not since: say what the bus was doing.
      int status = 0;
      const pid_t done = ::waitpid(pid_, &status, WNOHANG);
      std::ifstream e(err);
      const std::string stderr_text((std::istreambuf_iterator<char>(e)), std::istreambuf_iterator<char>());
      INFO("dbus-daemon " << (done == pid_ ? "exited, status " + std::to_string(status)
                                           : std::string("is still silent"))
                          << "; printed '" << address_ << "'; stderr: " << stderr_text);
      REQUIRE(address_.starts_with("unix:path="));
    }
  }
  ~PrivateBus() {
    ::kill(pid_, SIGTERM);
    int status = 0;
    ::waitpid(pid_, &status, 0);
  }
  PrivateBus(const PrivateBus&) = delete;
  PrivateBus& operator=(const PrivateBus&) = delete;
  [[nodiscard]] const std::string& address() const { return address_; }

  // A plain client connection to this bus.
  [[nodiscard]] sd_bus* connect() const {
    sd_bus* bus = nullptr;
    REQUIRE(sd_bus_new(&bus) >= 0);
    REQUIRE(sd_bus_set_address(bus, address_.c_str()) >= 0);
    REQUIRE(sd_bus_set_bus_client(bus, 1) >= 0);
    REQUIRE(sd_bus_start(bus) >= 0);
    return bus;
  }

 private:
  test::TempDir dir_;
  pid_t pid_ = -1;
  std::string address_;
};

std::string owner_of(sd_bus* bus, const std::string& name) {
  sd_bus_error error{};
  sd_bus_message* reply = nullptr;
  std::string owner;
  if (sd_bus_call_method(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                         "GetNameOwner", &error, &reply, "s", name.c_str()) >= 0) {
    const char* s = nullptr;
    if (sd_bus_message_read(reply, "s", &s) >= 0) owner = s;
  }
  sd_bus_message_unref(reply);
  sd_bus_error_free(&error);
  return owner;
}

int answer(sd_bus_message* m, void* user, sd_bus_error*) {
  if (sd_bus_message_is_method_call(m, "org.freedesktop.ReserveDevice1", "RequestRelease") <= 0) return 0;
  return sd_bus_reply_method_return(m, "b", *static_cast<int*>(user));
}

// Stands in for the desktop's sound server: holds a card's name and answers a request to release it.
class DesktopHolder {
 public:
  DesktopHolder(const PrivateBus& bus, const std::string& card, bool lets_go)
      : yes_(lets_go ? 1 : 0), bus_(bus.connect()) {
    REQUIRE(sd_bus_add_object(bus_, &slot_, reserve_object_path(card).c_str(), &answer, &yes_) >= 0);
    REQUIRE(sd_bus_request_name(bus_, reserve_bus_name(card).c_str(), SD_BUS_NAME_ALLOW_REPLACEMENT) >= 0);
    thread_ = std::jthread([this](const std::stop_token& st) {
      while (!st.stop_requested()) {
        while (sd_bus_process(bus_, nullptr) > 0) {
        }
        sd_bus_wait(bus_, 20'000);
      }
    });
  }
  ~DesktopHolder() {
    thread_.request_stop();
    thread_.join();
    sd_bus_slot_unref(slot_);
    sd_bus_flush_close_unref(bus_);
  }
  DesktopHolder(const DesktopHolder&) = delete;
  DesktopHolder& operator=(const DesktopHolder&) = delete;

 private:
  int yes_;
  sd_bus* bus_;
  sd_bus_slot* slot_ = nullptr;
  std::jthread thread_;
};

}  // namespace

TEST_CASE("ownership_16_cards_are_reserved_taken_from_a_holder_and_given_back", "[ownership][integration]") {
  if (!std::filesystem::exists(kDbusDaemon)) SKIP("dbus-daemon is not installed");
  PrivateBus bus;
  sd_bus* observer = bus.connect();

  auto cards = connect_reservations(bus.address());
  REQUIRE(cards.ok());
  REQUIRE_FALSE((*cards)->reserve("not-a-card").ok());

  SECTION("a free card is reserved, answers for itself, and is given back") {
    REQUIRE((*cards)->reserve("3").ok());
    REQUIRE((*cards)->reserve("3").ok());  // again: nothing to do
    REQUIRE_FALSE(owner_of(observer, reserve_bus_name("3")).empty());
    // Another program asking for the card is told no, and can read who holds it.
    sd_bus_error error{};
    sd_bus_message* reply = nullptr;
    REQUIRE(sd_bus_call_method(observer, reserve_bus_name("3").c_str(), reserve_object_path("3").c_str(),
                               "org.freedesktop.ReserveDevice1", "RequestRelease", &error, &reply, "i",
                               0) >= 0);
    int yes = 1;
    REQUIRE(sd_bus_message_read(reply, "b", &yes) >= 0);
    REQUIRE(yes == 0);
    sd_bus_message_unref(reply);
    char* app = nullptr;
    REQUIRE(sd_bus_get_property_string(observer, reserve_bus_name("3").c_str(),
                                       reserve_object_path("3").c_str(), "org.freedesktop.ReserveDevice1",
                                       "ApplicationName", &error, &app) >= 0);
    REQUIRE(std::string(app) == "HuygenSync");
    std::free(app);  // NOLINT
    sd_bus_error_free(&error);

    REQUIRE((*cards)->release("3").ok());
    REQUIRE(owner_of(observer, reserve_bus_name("3")).empty());
    REQUIRE((*cards)->release("3").ok());  // not held: not an error
  }

  SECTION("a holder that lets go loses the card to us, and gets nothing back until we release") {
    const DesktopHolder desktop(bus, "5", true);
    const std::string before = owner_of(observer, reserve_bus_name("5"));
    REQUIRE_FALSE(before.empty());
    REQUIRE((*cards)->reserve("5").ok());
    const std::string after = owner_of(observer, reserve_bus_name("5"));
    REQUIRE_FALSE(after.empty());
    REQUIRE(after != before);
    REQUIRE((*cards)->release("5").ok());
  }

  SECTION("a holder that refuses keeps the card") {
    const DesktopHolder desktop(bus, "6", false);
    const std::string before = owner_of(observer, reserve_bus_name("6"));
    const auto s = (*cards)->reserve("6");
    REQUIRE_FALSE(s.ok());
    REQUIRE(s.error().code == ErrorCode::kBusy);
    REQUIRE(owner_of(observer, reserve_bus_name("6")) == before);
    REQUIRE((*cards)->release("6").ok());
  }

  SECTION("a killed daemon's cards are free at once") {
    REQUIRE((*cards)->reserve("7").ok());
    cards->reset();  // the connection closes, as it does when the process dies
    REQUIRE(owner_of(observer, reserve_bus_name("7")).empty());
  }
  sd_bus_flush_close_unref(observer);
}
