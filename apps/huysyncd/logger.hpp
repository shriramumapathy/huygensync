// Logger: structured lines (logfmt) written by its own thread, so callers never block on stderr or the
// journal. Audio threads never log at all; everything else may. Under systemd (JOURNAL_STREAM set) each
// line carries a <priority> prefix that journald understands.
// Thread-safety: log() from any non-real-time thread.
#pragma once

#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "huysync/util/wall_clock.hpp"

namespace huysync::daemon {

enum class Level { kDebug = 0, kInfo = 1, kWarn = 2, kError = 3 };

class Logger {
 public:
  using Fields = std::vector<std::pair<std::string, std::string>>;
  Logger(const util::WallClock& wall, Level min_level, bool journald);
  ~Logger();
  Logger(const Logger&) = delete;
  Logger& operator=(const Logger&) = delete;

  void log(Level level, std::string_view message, const Fields& fields = {});
  // Formats one line (exposed for tests).
  static std::string format(std::int64_t unix_seconds, Level level, std::string_view message,
                            const Fields& fields, bool journald);

 private:
  void loop(const std::stop_token& st);
  const util::WallClock& wall_;
  Level min_;
  bool journald_;
  std::mutex mutex_;
  std::condition_variable_any cv_;
  std::deque<std::string> lines_;
  std::jthread thread_;
};

Level parse_level(std::string_view s);

}  // namespace huysync::daemon
