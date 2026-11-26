#include "ui_command_model.hpp"

#include <algorithm>
#include <sstream>

#include "huysync/api/api_server.hpp"

#include "cli.hpp"
#include "render.hpp"

namespace huysync::ctl {

using api::Json;

namespace {

bool is_enter(std::string_view t) { return t == "\r" || t == "\n"; }
bool is_backspace(std::string_view t) { return t == "\x7f" || t == "\b"; }

std::vector<std::string> lines_of(const std::string& text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string line; std::getline(in, line);) out.push_back(line);
  while (!out.empty() && out.back().empty()) out.pop_back();
  return out;
}

}  // namespace

std::vector<std::string> CommandLine::split(std::string_view line) {
  std::vector<std::string> words;
  std::string word;
  bool quoted = false;
  bool any = false;
  for (const char c : line) {
    if (c == '"') {
      quoted = !quoted;
      any = true;
    } else if (!quoted && (c == ' ' || c == '\t')) {
      if (any) words.push_back(std::move(word));
      word.clear();
      any = false;
    } else {
      word += c;
      any = true;
    }
  }
  if (any) words.push_back(std::move(word));
  return words;
}

const std::vector<std::string>& CommandLine::commands() {
  static const std::vector<std::string> words = [] {
    std::vector<std::string> out{"use", "help", "theme"};
    for (const auto& line : lines_of(usage())) {
      // "  word ..." lines start a command; deeper indents continue the one before.
      if (line.size() < 3 || line[0] != ' ' || line[1] != ' ' || line[2] == ' ' || line[2] == '(') continue;
      const auto end = line.find_first_of(" |", 2);
      out.push_back(line.substr(2, end - 2));
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
  }();
  return words;
}

void CommandLine::open() {
  active_ = true;
  text_.clear();
  history_at_ = history_.size();
}

bool CommandLine::on_key(std::string_view t) {
  if (!active_) {
    if (t == "\x1b" && !output_.empty()) {
      output_.clear();
      return true;
    }
    return false;
  }
  if (t == "\x1b" || t == "\x03") {
    active_ = false;
  } else if (is_enter(t)) {
    active_ = false;
    run();
  } else if (is_backspace(t)) {
    // Whole characters: drop UTF-8 continuation bytes with the byte that leads them.
    while (!text_.empty() && (static_cast<unsigned char>(text_.back()) & 0xC0U) == 0x80U) text_.pop_back();
    if (!text_.empty()) text_.pop_back();
  } else if (t == "\t") {
    complete();
  } else if (t == "\x1b[A" || t == "\x1bOA") {
    if (history_at_ > 0) text_ = history_[--history_at_];
  } else if (t == "\x1b[B" || t == "\x1bOB") {
    if (history_at_ < history_.size()) ++history_at_;
    text_ = history_at_ < history_.size() ? history_[history_at_] : std::string();
  } else if (!t.empty() && t[0] != '\x1b' && static_cast<unsigned char>(t[0]) >= 0x20) {
    if (text_.size() + t.size() <= kMaxText) text_ += t;
  }
  return true;  // while it is open, every key is the line's
}

void CommandLine::complete() {
  const auto words = split(text_);
  if (words.size() != 1 || text_.back() == ' ') return;  // only the command word
  std::vector<std::string> matches;
  for (const auto& c : commands()) {
    if (c.starts_with(words[0])) matches.push_back(c);
  }
  if (matches.size() == 1) {
    text_ = matches[0] + " ";
  } else if (!matches.empty()) {
    std::string all;
    for (const auto& m : matches) all += m + "  ";
    show("completions", all);
  }
}

void CommandLine::show(std::string title, const std::string& text) {
  title_ = std::move(title);
  output_ = lines_of(text);
  if (output_.empty()) output_.push_back("done");
}

void CommandLine::run() {
  const auto words = split(text_);
  if (words.empty()) return;
  if (history_.empty() || history_.back() != text_) history_.push_back(text_);
  while (history_.size() > kMaxHistory) history_.pop_front();
  if (words[0] == "help" || words[0] == "?") {
    show("help", usage() +
                     "  use ZONE                        (here) talk to another zone\n"
                     "  theme NAME                      (here) auto sand glacier lilac sage rose graphite "
                     "(-dark, -light)\n");
    return;
  }
  if (words[0] == "theme") {
    if (words.size() != 2 || !valid_ui_theme(words[1])) {
      show(text_, "theme auto|sand|glacier|lilac|sage|rose|graphite, or one with -dark or -light");
      return;
    }
    theme_ = words[1];
    show(text_, "theme " + words[1]);
    return;
  }
  if (words[0] == "use") {
    if (words.size() != 2 || !api::valid_zone_name(words[1])) {
      show(text_, "use ZONE: a zone's name (zone list shows them)");
      return;
    }
    zone_ = words[1];
    show(text_, "now talking to zone " + words[1]);
    return;
  }
  std::vector<std::string_view> views(words.begin(), words.end());
  auto cmd = parse_command(views);
  if (!cmd) {
    show(text_, cmd.error().message);
    return;
  }
  switch (cmd->kind) {
    case Command::Kind::kRequest:
      break;
    case Command::Kind::kTune:
      show(text_, "tuning is the Tune screen here (F3)");
      return;
    case Command::Kind::kTop:
    case Command::Kind::kUi:
      show(text_, "this is that already");
      return;
    default:
      show(text_, "run that one from a shell: huysyncctl " + text_);
      return;
  }
  TuneRequest req{cmd->method, cmd->params};
  pending_.push_back(req);
  immediate_.push_back(std::move(req));
  show(text_, "…");
}

std::vector<TuneRequest> CommandLine::take_requests() {
  std::vector<TuneRequest> out = std::move(immediate_);
  immediate_.clear();
  return out;
}

void CommandLine::on_reply(const TuneRequest& request, const std::string& error) {
  if (error.empty()) return;
  const auto it = std::find_if(pending_.begin(), pending_.end(), [&](const TuneRequest& p) {
    return p.method == request.method && p.params == request.params;
  });
  if (it == pending_.end()) return;
  pending_.erase(it);
  output_ = {"refused: " + error};
}

void CommandLine::on_result(const TuneRequest& request, const Json& result) {
  const auto it = std::find_if(pending_.begin(), pending_.end(), [&](const TuneRequest& p) {
    return p.method == request.method && p.params == request.params;
  });
  if (it == pending_.end()) return;
  pending_.erase(it);
  std::string text = render(request.method, result);
  if (result.is_object() && result.contains("job") && result["job"].is_number_integer())
    text += "\nstarted as job " + std::to_string(result["job"].get<std::int64_t>()) +
            " (: job N for how it is going)";
  output_ = lines_of(text);
  if (output_.empty()) output_.push_back("done");
}

std::optional<std::string> CommandLine::take_theme() {
  auto t = std::move(theme_);
  theme_.reset();
  return t;
}

std::optional<std::string> CommandLine::take_zone() {
  auto z = std::move(zone_);
  zone_.reset();
  return z;
}

}  // namespace huysync::ctl
