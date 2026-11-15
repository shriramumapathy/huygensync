// The commands for crossover, roles, layouts, presets and the group's equaliser.
#include <charconv>

#include "cli.hpp"

namespace huysync::ctl {
namespace {

using api::Json;
using Words = std::span<const std::string_view>;

constexpr const char* kOutputUsage =
    "output crossover ID [hp=HZ] [lp=HZ] [slope=24|48] | crossover ID off | "
    "role ID full|left|right|centre|sub [HZ] [--with-sub] | preset ID NAME | eq-bypass ID on|off | "
    "copy-eq FROM TO | response ID [POINTS]";
constexpr const char* kGroupUsage =
    "group eq JSON | eq preset NAME | eq bypass on|off | layout stereo|party|pair|stereo_sub|pair_sub [HZ] "
    "[--sub ID]";

Error usage_error(const std::string& m) { return Error{ErrorCode::kInvalidArgument, m}; }

std::optional<double> number(std::string_view s) {
  double v = 0.0;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || p != s.data() + s.size()) return std::nullopt;
  return v;
}

std::optional<bool> on_off(std::string_view s) {
  if (s == "on") return true;
  if (s == "off") return false;
  return std::nullopt;
}

Result<Command> crossover(Command c, Words rest) {
  if (rest.empty()) return usage_error(kOutputUsage);
  c.method = "output.set_crossover";
  if (rest.size() == 1 && rest[0] == "off") {
    c.params["high_pass_hz"] = 0.0;
    c.params["low_pass_hz"] = 0.0;
    return c;
  }
  for (const auto word : rest) {
    const auto eq = word.find('=');
    const auto key = word.substr(0, eq);
    const auto value = eq == std::string_view::npos ? std::nullopt : number(word.substr(eq + 1));
    if (!value) return usage_error(kOutputUsage);
    if (key == "hp") {
      c.params["high_pass_hz"] = *value;
    } else if (key == "lp") {
      c.params["low_pass_hz"] = *value;
    } else if (key == "slope" && *value == static_cast<double>(static_cast<int>(*value))) {
      c.params["slope_db"] = static_cast<int>(*value);
    } else {
      return usage_error(kOutputUsage);
    }
  }
  return c;
}

Result<Command> role(Command c, Words rest) {
  if (rest.empty()) return usage_error(kOutputUsage);
  c.method = "output.set_role";
  c.params["role"] = std::string(rest[0]);
  for (const auto word : rest.subspan(1)) {
    if (word == "--with-sub" && !c.params.contains("with_sub")) {
      c.params["with_sub"] = true;
    } else if (const auto hz = number(word); hz && !c.params.contains("crossover_hz")) {
      c.params["crossover_hz"] = *hz;
    } else {
      return usage_error(kOutputUsage);
    }
  }
  return c;
}

Result<Command> output_command(Words args) {
  if (args.size() < 2) return usage_error(kOutputUsage);
  Command c;
  const auto sub = args[0];
  const auto rest = args.subspan(2);
  if (sub == "copy-eq") {
    if (rest.size() != 1) return usage_error(kOutputUsage);
    c.method = "output.copy_eq";
    c.params["from"] = std::string(args[1]);
    c.params["to"] = std::string(rest[0]);
    return c;
  }
  c.params["id"] = std::string(args[1]);
  if (sub == "crossover") return crossover(std::move(c), rest);
  if (sub == "role") return role(std::move(c), rest);
  if (sub == "preset" && rest.size() == 1) {
    c.method = "output.set_eq_preset";
    c.params["preset"] = std::string(rest[0]);
    return c;
  }
  if (sub == "eq-bypass" && rest.size() == 1 && on_off(rest[0])) {
    c.method = "output.bypass_eq";
    c.params["bypass"] = *on_off(rest[0]);
    return c;
  }
  if (sub == "response" && rest.size() <= 1) {
    c.method = "output.response";
    if (rest.size() == 1) {
      const auto n = number(rest[0]);
      if (!n || *n != static_cast<double>(static_cast<int>(*n))) return usage_error(kOutputUsage);
      c.params["points"] = static_cast<int>(*n);
    }
    return c;
  }
  return usage_error(kOutputUsage);
}

Result<Command> group_eq(Words rest) {
  Command c;
  c.method = "group.set_eq";
  if (rest.size() == 2 && rest[0] == "preset") {
    c.params["preset"] = std::string(rest[1]);
    return c;
  }
  if (rest.size() == 2 && rest[0] == "bypass" && on_off(rest[1])) {
    c.params["bypass"] = *on_off(rest[1]);
    return c;
  }
  if (rest.size() == 1) {
    const auto j = Json::parse(rest[0], nullptr, false);
    if (!j.is_discarded() && j.is_array()) {
      c.params["bands"] = j;
      return c;
    }
  }
  return usage_error(kGroupUsage);
}

Result<Command> group_layout(Words rest) {
  if (rest.empty()) return usage_error(kGroupUsage);
  Command c;
  c.method = "group.set_layout";
  c.params["layout"] = std::string(rest[0]);
  for (std::size_t i = 1; i < rest.size(); ++i) {
    if (rest[i] == "--sub" && i + 1 < rest.size() && !c.params.contains("sub")) {
      c.params["sub"] = std::string(rest[++i]);
    } else if (const auto hz = number(rest[i]); hz && !c.params.contains("crossover_hz")) {
      c.params["crossover_hz"] = *hz;
    } else {
      return usage_error(kGroupUsage);
    }
  }
  return c;
}

bool is_output_word(std::string_view sub) {
  return sub == "crossover" || sub == "role" || sub == "preset" || sub == "eq-bypass" || sub == "copy-eq" ||
         sub == "response";
}

}  // namespace

std::optional<Result<Command>> parse_frequency_command(Words w) {
  if (w.empty()) return std::nullopt;
  const auto args = w.subspan(1);
  if (w[0] == "presets") {
    if (!args.empty()) return usage_error("presets takes no arguments");
    Command c;
    c.method = "eq.presets";
    return Result<Command>{c};
  }
  if (args.empty()) return std::nullopt;
  if (w[0] == "output" && is_output_word(args[0])) return output_command(args);
  if (w[0] == "group" && args[0] == "eq") return group_eq(args.subspan(1));
  if (w[0] == "group" && args[0] == "layout") return group_layout(args.subspan(1));
  return std::nullopt;
}

}  // namespace huysync::ctl
