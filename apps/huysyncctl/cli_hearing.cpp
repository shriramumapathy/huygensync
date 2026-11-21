// The commands for clearer dialogue and mono (voice) and the hearing check (hearing, output hearing).
#include <charconv>

#include "cli.hpp"

namespace huysync::ctl {
namespace {

using api::Json;
using Words = std::span<const std::string_view>;

constexpr const char* kVoiceUsage =
    "voice dialogue on [AMOUNT 0..1] | voice dialogue off | voice mono on|off";
constexpr const char* kHearingUsage =
    "hearing tone ID HZ LEVEL_DB [left|right|both] [MS] | hearing save NAME HZ:LEVEL_DB ... | hearing list | "
    "output hearing ID NAME|off";

Error usage_error(const std::string& m) { return Error{ErrorCode::kInvalidArgument, m}; }

std::optional<double> number(std::string_view s) {
  double v = 0.0;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || p != s.data() + s.size()) return std::nullopt;
  return v;
}

Result<Command> voice(Command c, Words a) {
  c.method = "group.set_voice";
  if (a.size() >= 2 && a[0] == "dialogue" && (a[1] == "on" || a[1] == "off")) {
    c.params["dialogue"] = a[1] == "on";
    if (a.size() == 3 && a[1] == "on") {
      const auto n = number(a[2]);
      if (!n) return usage_error(kVoiceUsage);
      c.params["amount"] = *n;
    } else if (a.size() != 2) {
      return usage_error(kVoiceUsage);
    }
    return c;
  }
  if (a.size() == 2 && a[0] == "mono" && (a[1] == "on" || a[1] == "off"))
    return c.params["mono"] = a[1] == "on", c;
  return usage_error(kVoiceUsage);
}

Result<Command> hearing(Command c, Words a) {
  if (a.size() == 1 && a[0] == "list") return c.method = "hearing.list", c;
  if ((a.size() >= 4 && a.size() <= 6) && a[0] == "tone") {
    const auto hz = number(a[2]);
    const auto level = number(a[3]);
    if (!hz || !level) return usage_error(kHearingUsage);
    c.method = "hearing.tone";
    c.params = Json{{"id", std::string(a[1])}, {"hz", *hz}, {"level_db", *level}};
    if (a.size() >= 5) {
      if (a[4] != "left" && a[4] != "right" && a[4] != "both") return usage_error(kHearingUsage);
      c.params["ear"] = std::string(a[4]);
    }
    if (a.size() == 6) {
      const auto ms = number(a[5]);
      if (!ms) return usage_error(kHearingUsage);
      c.params["ms"] = *ms;
    }
    return c;
  }
  if (a.size() >= 3 && a[0] == "save") {
    Json points = Json::array();
    for (const auto w : a.subspan(2)) {
      const auto colon = w.find(':');
      if (colon == std::string_view::npos) return usage_error(kHearingUsage);
      const auto hz = number(w.substr(0, colon));
      const auto level = number(w.substr(colon + 1));
      if (!hz || !level) return usage_error(kHearingUsage);
      points.push_back(Json{{"hz", *hz}, {"level_db", *level}});
    }
    c.method = "hearing.save";
    c.params = Json{{"name", std::string(a[1])}, {"points", points}};
    return c;
  }
  return usage_error(kHearingUsage);
}

}  // namespace

std::optional<Result<Command>> parse_hearing_command(Words w) {
  if (w.empty()) return std::nullopt;
  Command c;
  const auto cmd = w[0];
  const Words a = w.subspan(1);
  if (cmd == "voice") return voice(c, a);
  if (cmd == "hearing") return hearing(c, a);
  if (cmd == "output" && a.size() == 3 && a[0] == "hearing") {
    c.method = "output.set_hearing";
    c.params = Json{{"id", std::string(a[1])}};
    if (a[2] == "off") {
      c.params["off"] = true;
    } else {
      c.params["profile"] = std::string(a[2]);
    }
    return c;
  }
  return std::nullopt;
}

}  // namespace huysync::ctl
