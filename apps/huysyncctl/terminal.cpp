#include "terminal.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>

#include <poll.h>
#include <sys/ioctl.h>
#include <sys/signalfd.h>
#include <termios.h>
#include <unistd.h>

#include "posix/unique_fd.hpp"

namespace huysync::ctl {
namespace {

void write_all(std::string_view text) {
  while (!text.empty()) {
    const ssize_t n = ::write(STDOUT_FILENO, text.data(), text.size());
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return;
    text.remove_prefix(static_cast<std::size_t>(n));
  }
}

}  // namespace

struct Terminal::State {
  termios saved{};
  sigset_t old_mask{};
  backends::posix::UniqueFd signals;
  bool closed = false;
};

Terminal::Terminal(std::unique_ptr<State> state) : state_(std::move(state)) {}

Result<std::unique_ptr<Terminal>> Terminal::open() {
  if (::isatty(STDIN_FILENO) == 0 || ::isatty(STDOUT_FILENO) == 0)
    return Error{ErrorCode::kUnavailable, "this command needs a terminal"};
  auto state = std::make_unique<State>();
  if (::tcgetattr(STDIN_FILENO, &state->saved) != 0)
    return Error{ErrorCode::kIo, "cannot read the terminal settings"};

  sigset_t mask;
  sigemptyset(&mask);
  for (const int sig : {SIGINT, SIGTERM, SIGHUP, SIGQUIT}) sigaddset(&mask, sig);
  if (::sigprocmask(SIG_BLOCK, &mask, &state->old_mask) != 0)
    return Error{ErrorCode::kIo, "cannot block signals"};
  state->signals = backends::posix::UniqueFd(::signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK));
  if (!state->signals.valid()) {
    ::sigprocmask(SIG_SETMASK, &state->old_mask, nullptr);
    return Error{ErrorCode::kIo, "cannot watch for signals"};
  }

  termios raw = state->saved;
  raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO | ISIG | IEXTEN);
  raw.c_iflag &= ~static_cast<tcflag_t>(IXON | ICRNL);
  raw.c_cc[VMIN] = 0;
  raw.c_cc[VTIME] = 0;
  if (::tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0) {
    ::sigprocmask(SIG_SETMASK, &state->old_mask, nullptr);
    return Error{ErrorCode::kIo, "cannot switch the terminal to raw mode"};
  }
  write_all("\x1b[?1049h\x1b[?25l\x1b[2J");  // alternate screen, no cursor
  return std::unique_ptr<Terminal>(new Terminal(std::move(state)));
}

Terminal::~Terminal() {
  write_all("\x1b[0m\x1b[?25h\x1b[?1049l");
  ::tcsetattr(STDIN_FILENO, TCSAFLUSH, &state_->saved);
  ::sigprocmask(SIG_SETMASK, &state_->old_mask, nullptr);
}

bool Terminal::closed() const { return state_->closed; }

std::string Terminal::read_keys(Duration timeout) {
  std::array<pollfd, 2> fds{pollfd{STDIN_FILENO, POLLIN, 0}, pollfd{state_->signals.get(), POLLIN, 0}};
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count();
  if (::poll(fds.data(), fds.size(), static_cast<int>(ms)) <= 0) return {};
  if ((fds[1].revents & POLLIN) != 0) state_->closed = true;
  if ((fds[0].revents & (POLLHUP | POLLERR | POLLNVAL)) != 0) state_->closed = true;
  if ((fds[0].revents & POLLIN) == 0) return {};
  std::array<char, 256> buf{};
  const ssize_t n = ::read(STDIN_FILENO, buf.data(), buf.size());
  if (n <= 0) return {};
  return {buf.data(), static_cast<std::size_t>(n)};
}

Terminal::Size Terminal::size() const {
  winsize ws{};
  Size s;
  if (::ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col > 0 && ws.ws_row > 0) {
    s.cols = ws.ws_col;
    s.rows = ws.ws_row;
  }
  return s;
}

void Terminal::draw(const std::string& frame) {
  // Each line is cleared to its end and the rest of the screen after the last one, so nothing flickers
  // and nothing is left over from a longer frame.
  std::string out = "\x1b[H";
  for (const char c : frame) {
    if (c == '\n') {
      out += "\x1b[K\r\n";
    } else {
      out += c;
    }
  }
  out += "\x1b[K\x1b[J";
  write_all(out);
}

}  // namespace huysync::ctl
