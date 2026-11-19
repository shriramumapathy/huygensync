// 'huysyncctl ui', the command line: ':' opens it, and it takes every command 'huysyncctl' takes, parsed by
// the same parse_command, so the full-screen interface reaches everything the CLI reaches. The reply is
// shown as the CLI prints it (render). Also 'use ZONE' (talk to another zone) and 'help'. Tab completes
// the command word; up and down walk the commands typed before. Pure and unit-tested.
// Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tune.hpp"

namespace huysync::ctl {

class CommandLine {
 public:
  static constexpr std::size_t kMaxText = 256;
  static constexpr std::size_t kMaxHistory = 32;

  void open();
  [[nodiscard]] bool active() const { return active_; }
  // A key while the line is open, or Esc closing the output after it. True when it was taken.
  bool on_key(std::string_view token);
  std::vector<TuneRequest> take_requests();
  void on_reply(const TuneRequest& request, const std::string& error);
  void on_result(const TuneRequest& request, const api::Json& result);
  // A zone asked for with 'use', once.
  std::optional<std::string> take_zone();
  // A theme asked for with 'theme NAME', once.
  std::optional<std::string> take_theme();

  [[nodiscard]] const std::string& text() const { return text_; }
  // What the last command answered, line by line; empty when nothing is shown.
  [[nodiscard]] const std::vector<std::string>& output() const { return output_; }
  [[nodiscard]] const std::string& title() const { return title_; }
  void close_output() { output_.clear(); }

  // Splits a command line into words; "double quotes" keep spaces in one word.
  static std::vector<std::string> split(std::string_view line);
  // The command words 'huysyncctl' knows, from its usage text.
  static const std::vector<std::string>& commands();

 private:
  void run();
  void complete();
  void show(std::string title, const std::string& text);

  bool active_ = false;
  std::string text_;
  std::deque<std::string> history_;
  std::size_t history_at_ = 0;  // == history_.size(): the line being typed
  std::vector<TuneRequest> immediate_;
  std::vector<TuneRequest> pending_;  // sent from here, not answered yet
  std::optional<std::string> zone_;
  std::optional<std::string> theme_;
  std::string title_;
  std::vector<std::string> output_;
};

}  // namespace huysync::ctl
