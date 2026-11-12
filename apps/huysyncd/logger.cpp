#include "logger.hpp"

#include <cstdio>

namespace huysync::daemon {
namespace {
std::string_view name(Level l) {
  switch (l) {
    case Level::kDebug:
      return "debug";
    case Level::kInfo:
      return "info";
    case Level::kWarn:
      return "warn";
    case Level::kError:
      return "error";
  }
  return "info";
}
int priority(Level l) {  // syslog priorities for journald
  switch (l) {
    case Level::kDebug:
      return 7;
    case Level::kInfo:
      return 6;
    case Level::kWarn:
      return 4;
    case Level::kError:
      return 3;
  }
  return 6;
}
// logfmt quoting: anything with spaces, quotes or control characters is quoted and escaped.
std::string quote(std::string_view v) {
  bool plain = !v.empty();
  for (char c : v)
    plain = plain && c > ' ' && c != '"' && c != '=' && c != '\\' && static_cast<unsigned char>(c) < 0x7F;
  if (plain) return std::string(v);
  std::string out = "\"";
  for (char c : v) {
    if (c == '"' || c == '\\') {
      out += '\\';
      out += c;
    } else if (static_cast<unsigned char>(c) < 0x20) {
      char buf[8];
      std::snprintf(buf, sizeof(buf), "\\x%02x", static_cast<unsigned char>(c));
      out += buf;
    } else {
      out += c;
    }
  }
  return out + "\"";
}
}  // namespace

Level parse_level(std::string_view s) {
  if (s == "debug") return Level::kDebug;
  if (s == "warn") return Level::kWarn;
  if (s == "error") return Level::kError;
  return Level::kInfo;
}

std::string Logger::format(std::int64_t t, Level level, std::string_view message, const Fields& fields,
                           bool journald) {
  std::string line;
  if (journald) line += "<" + std::to_string(priority(level)) + ">";
  line += "time=" + std::to_string(t) + " level=" + std::string(name(level)) + " msg=" + quote(message);
  for (const auto& [k, v] : fields) line += " " + k + "=" + quote(v);
  return line + "\n";
}

Logger::Logger(const util::WallClock& wall, Level min_level, bool journald)
    : wall_(wall),
      min_(min_level),
      journald_(journald),
      thread_([this](const std::stop_token& st) { loop(st); }) {}

Logger::~Logger() {
  thread_.request_stop();
  cv_.notify_all();
}

void Logger::log(Level level, std::string_view message, const Fields& fields) {
  if (level < min_) return;
  std::string line = format(wall_.unix_seconds(), level, message, fields, journald_);
  {
    const std::lock_guard lock(mutex_);
    if (lines_.size() < 10000) lines_.push_back(std::move(line));  // never grow without bound
  }
  cv_.notify_one();
}

void Logger::loop(const std::stop_token& st) {
  for (;;) {
    std::deque<std::string> batch;
    {
      std::unique_lock lock(mutex_);
      cv_.wait(lock, st, [&] { return !lines_.empty(); });
      batch.swap(lines_);
    }
    for (const auto& l : batch) std::fputs(l.c_str(), stderr);
    std::fflush(stderr);
    if (st.stop_requested() && batch.empty()) return;
    if (st.stop_requested()) {
      const std::lock_guard lock(mutex_);
      if (lines_.empty()) return;
    }
  }
}

}  // namespace huysync::daemon
