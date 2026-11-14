// Terminal: the controlling terminal in raw mode on the alternate screen, for 'huysyncctl tune'.
// Contract: while it exists, keys arrive unbuffered and unechoed, and SIGINT, SIGTERM, SIGHUP and SIGQUIT
// are turned into closed() instead of ending the process, so the destructor always runs and puts the
// terminal back exactly as it was. POSIX only.
// Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <memory>
#include <string>

#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::ctl {

class Terminal {
 public:
  // Fails when standard input or output is not a terminal.
  static Result<std::unique_ptr<Terminal>> open();
  ~Terminal();
  Terminal(const Terminal&) = delete;
  Terminal& operator=(const Terminal&) = delete;

  // The bytes typed within `timeout` (empty when none were).
  std::string read_keys(Duration timeout);
  // True once the terminal went away or a signal asked the program to end.
  [[nodiscard]] bool closed() const;
  struct Size {
    int cols = 80;
    int rows = 24;
  };
  [[nodiscard]] Size size() const;
  // Replaces what is on the screen with `frame` (lines separated by '\n').
  void draw(const std::string& frame);

 private:
  struct State;
  explicit Terminal(std::unique_ptr<State> state);
  std::unique_ptr<State> state_;
};

}  // namespace huysync::ctl
