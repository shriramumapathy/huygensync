// huysyncctl argument handling: turns a command line into one API request. Pure, so it is unit-tested.
#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "huysync/api/protocol.hpp"

namespace huysync::ctl {

struct GlobalOptions {
  std::string socket;
  bool json = false;
  double timeout_s = 10.0;
  std::string zone;  // empty: the main zone
};

struct Command {
  enum class Kind { kRequest, kTop, kTune, kUi, kDiagnose, kHelp } kind = Kind::kRequest;
  std::string method;
  api::Json params = api::Json::object();
  bool wait_for_job = false;  // e.g. calibrate --wait: block until the job finishes
  std::string out_file;       // diagnose --out
  std::string theme;          // ui --theme: empty means HUYSYNC_THEME, or auto
};

// Splits global options (--socket, --json, --timeout) from the command words.
Result<GlobalOptions> parse_globals(std::span<const std::string_view> args, std::size_t& first_command);
Result<Command> parse_command(std::span<const std::string_view> words);
// The frequency commands (crossover, role, preset, eq-bypass, copy-eq, response, group eq, group layout,
// presets); nullopt when the words are none of them. Used by parse_command.
std::optional<Result<Command>> parse_frequency_command(std::span<const std::string_view> words);
// Scenes, night mode, compressor, loudness, sleep timer, source stop; nullopt when none of them.
std::optional<Result<Command>> parse_dynamics_command(std::span<const std::string_view> words);
// Clearer dialogue and mono (voice), the hearing check, output hearing; nullopt when none of them.
std::optional<Result<Command>> parse_hearing_command(std::span<const std::string_view> words);
std::string usage();
// The terminal UI's themes (the web UI's, by name), and auto.
bool valid_ui_theme(std::string_view name);

}  // namespace huysync::ctl
