#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "posix/unix_socket_transport.hpp"
#include "support/temp_dir.hpp"

extern char** environ;

using namespace huysync;
using namespace std::chrono_literals;

namespace {

// A child process with its stdout and stderr captured through pipes; nothing here sleeps.
struct Child {
  pid_t pid = -1;
  int out = -1;
  int err = -1;
};

Child spawn(const std::vector<std::string>& argv) {
  int o[2];
  int e[2];
  REQUIRE(::pipe(o) == 0);
  REQUIRE(::pipe(e) == 0);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_adddup2(&fa, o[1], 1);
  posix_spawn_file_actions_adddup2(&fa, e[1], 2);
  posix_spawn_file_actions_addclose(&fa, o[0]);
  posix_spawn_file_actions_addclose(&fa, e[0]);
  std::vector<char*> args;
  for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  // The child gets a clean environment apart from what it needs (no LD_LIBRARY_PATH; see PROGRESS.md).
  std::vector<std::string> env_s;
  for (char** e2 = environ; *e2 != nullptr; ++e2) {
    if (std::string_view(*e2).starts_with("LD_LIBRARY_PATH=")) continue;
    env_s.emplace_back(*e2);
  }
  std::vector<char*> env;
  for (auto& s : env_s) env.push_back(s.data());
  env.push_back(nullptr);
  Child c;
  REQUIRE(posix_spawn(&c.pid, args[0], &fa, nullptr, args.data(), env.data()) == 0);
  posix_spawn_file_actions_destroy(&fa);
  ::close(o[1]);
  ::close(e[1]);
  c.out = o[0];
  c.err = e[0];
  return c;
}

// `argv` with a pseudo-terminal of `cols` x `rows` as its stdin, stdout and stderr. `out` of the result is
// the terminal's other end: what the program draws is read from it and keys are written to it.
// The last `n` bytes a terminal was sent, without its CSI sequences: what a failing check shows.
std::string plain_tail(const std::string& screen, std::size_t n) {
  const std::string tail = screen.substr(screen.size() > n ? screen.size() - n : 0);
  std::string out;
  for (std::size_t i = 0; i < tail.size(); ++i) {
    if (tail[i] == '\x1b' && i + 1 < tail.size() && tail[i + 1] == '[') {
      i += 2;
      while (i < tail.size() && !(tail[i] >= '@' && tail[i] <= '~')) ++i;
      continue;
    }
    out += tail[i];
  }
  return out;
}

Child spawn_on_terminal(const std::vector<std::string>& argv, unsigned short cols, unsigned short rows) {
  const int master = ::posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
  REQUIRE(master >= 0);
  REQUIRE(::grantpt(master) == 0);
  REQUIRE(::unlockpt(master) == 0);
  char name[128];
  REQUIRE(::ptsname_r(master, name, sizeof(name)) == 0);
  const winsize size{rows, cols, 0, 0};
  REQUIRE(::ioctl(master, TIOCSWINSZ, &size) == 0);
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  for (const int fd : {0, 1, 2}) posix_spawn_file_actions_addopen(&fa, fd, name, O_RDWR, 0);
  std::vector<char*> args;
  for (const auto& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  std::vector<std::string> env_s{"TERM=xterm-256color"};
  for (char** e = environ; *e != nullptr; ++e) {
    const std::string_view v(*e);
    if (!v.starts_with("LD_LIBRARY_PATH=") && !v.starts_with("TERM=") && !v.starts_with("NO_COLOR="))
      env_s.emplace_back(v);
  }
  std::vector<char*> env;
  for (auto& v : env_s) env.push_back(v.data());
  env.push_back(nullptr);
  Child c;
  REQUIRE(posix_spawn(&c.pid, args[0], &fa, nullptr, args.data(), env.data()) == 0);
  posix_spawn_file_actions_destroy(&fa);
  c.out = master;
  return c;
}

// Reads `fd` until EOF or until `until` appears (if given) or the timeout passes.
std::string read_all(int fd, std::chrono::milliseconds timeout, const std::string& until = {}) {
  std::string s;
  char buf[4096];
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (std::chrono::steady_clock::now() < deadline) {
    pollfd p{fd, POLLIN, 0};
    const auto left =
        std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
    if (::poll(&p, 1, static_cast<int>(std::max<long>(left.count(), 1))) <= 0) continue;
    const ssize_t n = ::read(fd, buf, sizeof(buf));
    if (n <= 0) break;
    s.append(buf, static_cast<std::size_t>(n));
    if (!until.empty() && s.find(until) != std::string::npos) break;
  }
  return s;
}

int wait_exit(pid_t pid) {
  int status = 0;
  ::waitpid(pid, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

struct Result2 {
  int code;
  std::string out;
  std::string err;
};

class DaemonFixture {
 public:
  DaemonFixture() {
    socket_ = (dir_.path() / "huysync.sock").string();
    daemon_ = spawn({HUYSYNCD, "--backend", "fake", "--fake-devices", "3", "--no-bluetooth", "--no-realtime",
                     "--socket", socket_, "--config-dir", (dir_.path() / "config").string(), "--state-dir",
                     (dir_.path() / "state").string()});
    log_ = read_all(daemon_.err, 20s, "huysyncd started");
    REQUIRE(log_.find("huysyncd started") != std::string::npos);
  }
  ~DaemonFixture() {
    if (daemon_.pid > 0) {
      ::kill(daemon_.pid, SIGKILL);
      wait_exit(daemon_.pid);
    }
  }
  Result2 ctl(std::vector<std::string> args, std::chrono::milliseconds timeout = 30s) {
    std::vector<std::string> argv{HUYSYNCCTL, "--socket", socket_};
    argv.insert(argv.end(), args.begin(), args.end());
    const Child c = spawn(argv);
    Result2 r;
    r.out = read_all(c.out, timeout);
    r.err = read_all(c.err, 1s);
    r.code = wait_exit(c.pid);
    ::close(c.out);
    ::close(c.err);
    return r;
  }
  int stop_with(int sig) {
    ::kill(daemon_.pid, sig);
    log_ += read_all(daemon_.err, 20s);
    const int code = wait_exit(daemon_.pid);
    daemon_.pid = -1;
    return code;
  }
  int wait_for_exit() {
    log_ += read_all(daemon_.err, 20s);
    const int code = wait_exit(daemon_.pid);
    daemon_.pid = -1;
    return code;
  }
  const std::string& socket() const { return socket_; }
  std::filesystem::path dir() const { return dir_.path(); }
  const std::string& log() const { return log_; }

 private:
  test::TempDir dir_;
  std::string socket_;
  Child daemon_;
  std::string log_;
};

}  // namespace

TEST_CASE("a scripted session drives the daemon through huysyncctl", "[integration][daemon]") {
  DaemonFixture d;
  auto r = d.ctl({"status"});
  INFO(r.err);
  REQUIRE(r.code == 0);
  REQUIRE(r.out.find("running:        yes") != std::string::npos);
  r = d.ctl({"--json", "devices"});
  REQUIRE(r.code == 0);
  REQUIRE(r.out.find("\"fake-2\"") != std::string::npos);
  for (const char* id : {"fake-0", "fake-1", "fake-2"}) REQUIRE(d.ctl({"group", "add", id, "120"}).code == 0);
  REQUIRE(d.ctl({"source", "select", "tone", "frequency=440"}).code == 0);
  REQUIRE(d.ctl({"output", "gain", "fake-1", "0.5"}).code == 0);
  REQUIRE(d.ctl({"output", "gain", "fake-1", "7"}).code == 1);  // rejected, not clamped
  REQUIRE(d.ctl({"output", "trim", "fake-2", "-3"}).code == 0);
  r = d.ctl({"calibrate", "--wait"}, 120s);
  INFO(r.out << r.err);
  REQUIRE(r.code == 0);
  REQUIRE(r.out.find("calibration succeeded") != std::string::npos);
  // A job that outlasts the reply timeout is still waited for (found under load: the wait gave up after
  // one quiet timeout although the daemon was working).
  r = d.ctl({"--timeout", "1", "calibrate", "--wait"}, 120s);
  INFO(r.out << r.err);
  REQUIRE(r.code == 0);
  REQUIRE(r.out.find("calibration succeeded") != std::string::npos);
  r = d.ctl({"--json", "group", "list"});
  REQUIRE(r.out.find("\"latency_source\":\"acoustic\"") != std::string::npos);
  REQUIRE(d.ctl({"profile", "save", "Living room"}).code == 0);
  REQUIRE(d.ctl({"group", "remove", "fake-0"}).code == 0);
  REQUIRE(d.ctl({"profile", "load", "Living room"}).code == 0);
  r = d.ctl({"--json", "group", "list"});
  REQUIRE(r.out.find("\"fake-0\"") != std::string::npos);
  REQUIRE(d.ctl({"top", "--once"}).code == 0);
  r = d.ctl({"diagnose"});
  REQUIRE(r.code == 0);
  REQUIRE(r.out.find("\"telemetry\"") != std::string::npos);
  REQUIRE(d.ctl({"config", "set", "engine.latency_mode=safe"}).code == 0);
  // Bluetooth commands wait for the operation and say how it ended (simulated devices only).
  REQUIRE(d.ctl({"scan", "on"}).code == 0);
  REQUIRE(d.ctl({"pair", "AA:BB:CC:00:00:01"}).code == 0);
  r = d.ctl({"connect", "AA:BB:CC:00:00:01"});
  INFO(r.out << r.err);
  REQUIRE(r.code == 0);
  REQUIRE(r.out.find("connect AA:BB:CC:00:00:01: done") != std::string::npos);
  r = d.ctl({"connect", "AA:BB:CC:00:00:99"});
  REQUIRE(r.code == 1);
  REQUIRE(r.err.find("failed") != std::string::npos);
  // Ownership: the simulated daemon holds simulated outputs; giving them back empties the group.
  r = d.ctl({"ownership"});
  REQUIRE(r.out.find("held by HuygenSync") != std::string::npos);
  r = d.ctl({"release"});
  INFO(r.out << r.err);
  REQUIRE(r.code == 0);
  REQUIRE(r.out.find("with the desktop") != std::string::npos);
  r = d.ctl({"--json", "group", "list"});
  REQUIRE(r.out.find("\"fake-0\"") == std::string::npos);
  r = d.ctl({"takeover"});
  REQUIRE(r.code == 0);
  REQUIRE(r.out.find("held by HuygenSync") != std::string::npos);
  REQUIRE(d.ctl({"shutdown"}).code == 0);
  REQUIRE(d.wait_for_exit() == 0);
  REQUIRE(d.log().find("huysyncd stopped") != std::string::npos);
  REQUIRE_FALSE(std::filesystem::exists(d.socket()));
}

TEST_CASE("ownership_17_release_with_no_record_changes_nothing_and_exits_cleanly", "[integration][daemon]") {
  test::TempDir dir;
  const auto state = dir.path() / "state";
  const Child c = spawn({HUYSYNCD, "--release", "--state-dir", state.string(), "--config-dir",
                         (dir.path() / "config").string()});
  const std::string err = read_all(c.err, 20s);
  REQUIRE(wait_exit(c.pid) == 0);
  ::close(c.out);
  ::close(c.err);
  REQUIRE(err.find("nothing to release") != std::string::npos);
  // No record, so nothing was created either.
  REQUIRE((!std::filesystem::exists(state) || std::filesystem::is_empty(state)));
}

TEST_CASE("instance_02_a_second_daemon_on_the_same_state_refuses_to_start_and_changes_nothing",
          "[integration][daemon]") {
  DaemonFixture d;
  // Its own socket, so only the state directory is shared: the socket check alone would let it through.
  const Child c = spawn({HUYSYNCD, "--backend", "fake", "--no-bluetooth", "--no-realtime", "--socket",
                         (d.dir() / "second.sock").string(), "--config-dir", (d.dir() / "config").string(),
                         "--state-dir", (d.dir() / "state").string()});
  const std::string err = read_all(c.err, 20s);
  REQUIRE(wait_exit(c.pid) != 0);
  ::close(c.out);
  ::close(c.err);
  REQUIRE(err.find("another huysyncd is running") != std::string::npos);
  REQUIRE(err.find("huysyncd started") == std::string::npos);
  REQUIRE(d.ctl({"status"}).code == 0);  // the first one is untouched
}

TEST_CASE("the daemon survives a client that disconnects mid-request", "[integration][daemon]") {
  DaemonFixture d;
  {
    auto c = backends::posix::UnixSocketClient::connect(d.socket());
    REQUIRE(c.ok());
    // Half a request, no newline, then the connection is dropped.
    const std::string half = R"({"jsonrpc":"2.0","id":1,"method":"group.add","params":{"id":"fak)";
    REQUIRE(c->send(half).ok());
  }
  {
    auto c = backends::posix::UnixSocketClient::connect(d.socket());
    REQUIRE(c->send(R"({"jsonrpc":"2.0","id":1,"method":"engine.status"})").ok());
  }  // gone before the reply arrives
  REQUIRE(d.ctl({"status"}).code == 0);
  REQUIRE(d.ctl({"devices"}).code == 0);
}

TEST_CASE("SIGTERM leads to a clean, joined shutdown", "[integration][daemon]") {
  DaemonFixture d;
  REQUIRE(d.ctl({"group", "add", "fake-0"}).code == 0);
  REQUIRE(d.ctl({"source", "select", "tone"}).code == 0);
  REQUIRE(d.stop_with(SIGTERM) == 0);
  REQUIRE(d.log().find("signal received") != std::string::npos);
  REQUIRE(d.log().find("huysyncd stopped") != std::string::npos);
  REQUIRE_FALSE(std::filesystem::exists(d.socket()));
}

// The settings of one output in the daemon's state, as text: from its id to the end of its object.
std::string output_state(DaemonFixture& d, const std::string& id) {
  const auto r = d.ctl({"--json", "state"});
  REQUIRE(r.code == 0);
  const auto from = r.out.find("\"" + id + "\":{");
  REQUIRE(from != std::string::npos);
  return r.out.substr(from, r.out.find("\"trim_ms\"", from) - from);
}

// 'huysyncctl ui' on a pseudo-terminal, with the fake daemon behind it.
class UiSession {
 public:
  explicit UiSession(DaemonFixture& d) : d_(d) {
    ui_ = spawn_on_terminal({HUYSYNCCTL, "--socket", d.socket(), "ui"}, 110, 30);
    // The selected speaker's keys on Now ("[r]" is drawn whole): the first frame with a speaker in it.
    screen_ = read_all(ui_.out, 20s, "[r]");
  }
  ~UiSession() {
    if (ui_.pid > 0) {
      ::kill(ui_.pid, SIGKILL);
      wait_exit(ui_.pid);
    }
    ::close(ui_.out);
  }
  void type(std::string_view keys) {
    REQUIRE(::write(ui_.out, keys.data(), keys.size()) == static_cast<ssize_t>(keys.size()));
  }
  // Waits until the daemon's state of `id` holds `text`. The terminal is read meanwhile: a program whose
  // output nobody reads stops.
  bool reaches(const std::string& id, const std::string& text) {
    return until([&] { return output_state(d_, id).find(text) != std::string::npos; });
  }
  // Waits until `ok` holds, reading the terminal meanwhile.
  template <typename Fn>
  bool until(Fn ok) {
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    while (std::chrono::steady_clock::now() < deadline) {
      if (ok()) return true;
      screen_ += read_all(ui_.out, 100ms);
    }
    return false;
  }
  int finish() {
    screen_ += read_all(ui_.out, 20s);  // until the terminal closes
    const int code = wait_exit(ui_.pid);
    ui_.pid = -1;
    return code;
  }
  void signal(int sig) const { ::kill(ui_.pid, sig); }
  const std::string& screen() const { return screen_; }

 private:
  DaemonFixture& d_;
  Child ui_;
  std::string screen_;
};

TEST_CASE("ui_19_keys_typed_into_a_terminal_change_the_daemon_and_quitting_puts_the_terminal_back",
          "[integration][daemon][ui]") {
  DaemonFixture d;
  for (const char* id : {"fake-0", "fake-1"}) REQUIRE(d.ctl({"group", "add", id, "120"}).code == 0);
  UiSession ui(d);
  REQUIRE(ui.screen().find("\x1b[?1049h") != std::string::npos);  // on the alternate screen
  // Enter opens the selected speaker's details, once telemetry has drawn a speaker to open (Home opens the
  // selected one with how far it is from the others).
  const bool named =
      ui.until([&] { return plain_tail(ui.screen(), 20000).find("from the others") != std::string::npos; });
  INFO(plain_tail(ui.screen(), 3000));
  REQUIRE(named);
  ui.type("\r");
  ui.type("hhh");  // the first output 3 dB down
  const bool down = ui.reaches("fake-0", "\"gain\":0.70794");
  INFO(plain_tail(ui.screen(), 2500));
  REQUIRE(down);
  ui.type("j");
  ui.type("m");
  REQUIRE(ui.reaches("fake-1", "\"muted\":true"));
  ui.type("s");
  REQUIRE(ui.reaches("fake-1", "\"solo\":true"));
  ui.type("b");
  ui.type("L");  // balance five steps to the right
  REQUIRE(ui.reaches("fake-1", "\"balance\":0.25"));
  ui.type("x");
  ui.type("x");
  ui.type("L");  // a quarter of the source's right into its left
  REQUIRE(ui.reaches("fake-1", "\"lr\":0.25"));
  REQUIRE(ui.reaches("fake-1", "\"route\":\"custom\""));
  ui.type("i");
  REQUIRE(ui.reaches("fake-1", "\"inverted\":true"));
  ui.type("6");       // Tune
  ui.type("\x1b[C");  // the lag of the selected output one step (25 ms) up
  REQUIRE(ui.reaches("fake-1", "\"latency_ms\":145.0"));
  ui.type("3");       // Sound: the equalizer
  ui.type("a");       // a band at 1 kHz
  ui.type("\x1b[A");  // half a decibel up, twice
  ui.type("\x1b[A");
  REQUIRE(ui.reaches("fake-1", "\"gain_db\":1.0"));
  ui.type("h");  // the high-pass comes in
  REQUIRE(ui.reaches("fake-1", "\"high_pass_hz\":20.0"));
  ui.type(" ");  // compare without the equaliser
  REQUIRE(ui.reaches("fake-1", "\"eq_bypass\":true"));
  ui.type("]");
  ui.type("q");
  REQUIRE(ui.finish() == 0);
  REQUIRE(ui.screen().find("\x1b[?1049l") != std::string::npos);  // back on the normal screen
  // The solo was an aid of the screen and ended with it; the settings stay.
  const std::string after = output_state(d, "fake-1");
  REQUIRE(after.find("\"solo\":false") != std::string::npos);
  REQUIRE(after.find("\"eq_bypass\":false") != std::string::npos);  // so did the comparison
  REQUIRE(after.find("\"gain_db\":1.0") != std::string::npos);
  REQUIRE(after.find("\"muted\":true") != std::string::npos);
  REQUIRE(after.find("\"inverted\":true") != std::string::npos);
  REQUIRE(d.ctl({"--json", "state"}).out.find("\"volume\":1.12201") != std::string::npos);  // +1 dB
}

TEST_CASE("ui_21_the_command_line_the_system_screen_and_zones_work_in_a_terminal",
          "[integration][daemon][ui]") {
  DaemonFixture d;
  REQUIRE(d.ctl({"group", "add", "fake-0", "120"}).code == 0);
  UiSession ui(d);
  // Any CLI command, from inside the interface.
  ui.type(":output gain fake-0 0.5\r");
  REQUIRE(ui.reaches("fake-0", "\"gain\":0.5"));
  // Settings (7): the latency mode steps on from what the daemon has.
  ui.type("7");
  REQUIRE(ui.until([&] { return ui.screen().find("Health") != std::string::npos; }));
  REQUIRE(ui.until([&] { return ui.screen().find("balanced") != std::string::npos; }));
  ui.type("l");
  REQUIRE(ui.until(
      [&] { return d.ctl({"--json", "state"}).out.find("\"latency_mode\":\"safe\"") != std::string::npos; }));
  // A zone made, entered, and given a speaker, all from the terminal.
  ui.type(":zone create den\r");
  REQUIRE(ui.until([&] { return d.ctl({"zone", "list"}).out.find("den") != std::string::npos; }));
  ui.type(":use den\r");
  // The zone line names it (" den  ·  ...").
  REQUIRE(ui.until([&] { return plain_tail(ui.screen(), 20000).find(" den  ·  ") != std::string::npos; }));
  ui.type(":group add fake-1 90 --no-calibrate\r");
  REQUIRE(ui.until([&] {
    return d.ctl({"--zone", "den", "--json", "state"}).out.find("\"fake-1\":{") != std::string::npos;
  }));
  REQUIRE(d.ctl({"--json", "state"}).out.find("\"fake-1\":{") == std::string::npos);  // not in main
  ui.type("q");
  REQUIRE(ui.finish() == 0);
}

TEST_CASE("ui_20_a_signal_or_a_closed_terminal_ends_the_interface_in_order", "[integration][daemon][ui]") {
  DaemonFixture d;
  for (const char* id : {"fake-0", "fake-1"}) REQUIRE(d.ctl({"group", "add", id, "120"}).code == 0);
  for (const int sig : {SIGHUP, SIGTERM, SIGINT, SIGQUIT}) {
    UiSession ui(d);
    ui.type("s");
    REQUIRE(ui.reaches("fake-0", "\"solo\":true"));
    ui.signal(sig);
    INFO("signal " << sig);
    REQUIRE(ui.finish() == 0);
    REQUIRE(ui.screen().find("\x1b[?1049l") != std::string::npos);
    REQUIRE(output_state(d, "fake-0").find("\"solo\":false") != std::string::npos);
  }
  // Without a terminal there is nothing to draw on.
  const auto r = d.ctl({"ui"});
  REQUIRE(r.code == 2);
  REQUIRE(r.err.find("needs a terminal") != std::string::npos);
  // The daemon going away is said, on a terminal that is back to normal.
  UiSession ui(d);
  REQUIRE(d.ctl({"shutdown"}).code == 0);
  REQUIRE(ui.finish() == 3);
  REQUIRE(ui.screen().find("\x1b[?1049l") != std::string::npos);
  REQUIRE(d.wait_for_exit() == 0);
}

TEST_CASE("huysyncctl reports usage errors and an absent daemon", "[integration][daemon]") {
  test::TempDir dir;
  const Child bad = spawn({HUYSYNCCTL, "frobnicate"});
  read_all(bad.out, 5s);
  REQUIRE(wait_exit(bad.pid) == 2);
  const Child absent = spawn({HUYSYNCCTL, "--socket", (dir.path() / "nope.sock").string(), "status"});
  read_all(absent.out, 5s);
  REQUIRE(wait_exit(absent.pid) == 3);
}
