#include <algorithm>
#include <cmath>
#include <cstdio>

#include "tune.hpp"

namespace huysync::ctl {
namespace {

using api::Json;

// 256-colour SGR parameters. Nothing here is emitted when colour is off.
constexpr const char* kPlain = "";
constexpr const char* kDim = "38;5;244";
constexpr const char* kFaint = "38;5;238";
constexpr const char* kAccent = "1;38;5;87";
constexpr const char* kBold = "1";
constexpr const char* kGood = "38;5;114";
constexpr const char* kWarn = "38;5;221";
constexpr const char* kBad = "38;5;203";
constexpr const char* kLag = "38;5;213";
constexpr const char* kLagIdle = "38;5;97";

std::size_t cells(std::string_view s) {  // code points; every glyph drawn here is one cell wide
  std::size_t n = 0;
  for (const char c : s) n += (static_cast<unsigned char>(c) & 0xC0U) != 0x80U ? 1U : 0U;
  return n;
}

// Names and ids come from devices: anything that is not printable must not reach the terminal as-is.
std::string clean(std::string_view s) {
  std::string out;
  for (const char c : s) {
    const auto u = static_cast<unsigned char>(c);
    out += u < 0x20U || u == 0x7FU ? '?' : c;
  }
  return out;
}

std::string clip(std::string_view s, std::size_t width) {
  if (cells(s) <= width) return std::string(s);
  std::string out;
  std::size_t n = 0;
  for (std::size_t i = 0; i < s.size(); ++i) {
    const bool starts = (static_cast<unsigned char>(s[i]) & 0xC0U) != 0x80U;
    if (starts && n + 1 >= width) break;
    n += starts ? 1U : 0U;
    out += s[i];
  }
  return width == 0 ? std::string() : out + "…";
}

std::string repeat(std::string_view glyph, std::size_t n) {
  std::string out;
  for (std::size_t i = 0; i < n; ++i) out += glyph;
  return out;
}

std::string fixed(double v, int decimals) {
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.*f", decimals, v);
  return buf;
}

// A line built from styled pieces, so its width is known without parsing escape sequences back out.
class Line {
 public:
  Line& add(std::string_view text, const char* style = kPlain) {
    parts_.push_back({std::string(text), style});
    return *this;
  }
  [[nodiscard]] std::size_t width() const {
    std::size_t w = 0;
    for (const auto& p : parts_) w += cells(p.text);
    return w;
  }
  Line& fill_to(std::size_t w, std::string_view glyph = " ", const char* style = kPlain) {
    if (width() < w) add(repeat(glyph, w - width()), style);
    return *this;
  }
  [[nodiscard]] std::string str(std::size_t max_width, bool color) const {
    std::string out;
    std::size_t used = 0;
    for (const auto& p : parts_) {
      if (used >= max_width) break;
      const std::string text = cells(p.text) <= max_width - used ? p.text : clip(p.text, max_width - used);
      used += cells(text);
      if (color && p.style[0] != '\0') {
        out += "\x1b[" + std::string(p.style) + "m" + text + "\x1b[0m";
      } else {
        out += text;
      }
    }
    return out;
  }

 private:
  struct Part {
    std::string text;
    const char* style;
  };
  std::vector<Part> parts_;
};

std::string sparkline(const std::deque<double>& history, std::size_t width) {
  static constexpr const char* kLevels[] = {"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
  std::string out;
  const std::size_t skip = history.size() > width ? history.size() - width : 0;
  for (std::size_t i = skip; i < history.size(); ++i) {
    const double level = std::min(std::fabs(history[i]) / 5.0, 1.0);  // full height at 5 ms
    out += kLevels[static_cast<std::size_t>(std::lround(level * 7.0))];
  }
  return repeat(" ", width - (history.size() - skip)) + out;
}

const char* state_style(const std::string& state) {
  if (state == "locked") return kGood;
  if (state == "degraded" || state == "starting" || state == "syncing") return kWarn;
  return kBad;
}

void header(std::vector<Line>& lines, const TuneModel& m, std::size_t w) {
  const std::string kind = m.group().value("kind", std::string("speakers"));
  Line top;
  top.add("╭─ ", kFaint).add("HuygenSync", kAccent).add(" · tune by ear ", kDim);
  top.fill_to(w > kind.size() + 4 ? w - kind.size() - 4 : 0, "─", kFaint);
  top.add(" " + kind + " ", kDim).add("─╮", kFaint);
  lines.push_back(std::move(top));

  const Json sync = m.group().value("sync", Json::object());
  const std::string verdict = sync.value("verdict", std::string("idle"));
  const char* style = verdict == "in_sync"       ? kGood
                      : verdict == "acceptable"  ? kWarn
                      : verdict == "out_of_sync" ? kBad
                                                 : kDim;
  Line info;
  info.add("│ ", kFaint).add("source ", kDim).add(clean(m.engine().value("source", std::string("-"))));
  info.add("   group latency ", kDim).add(fixed(m.engine().value("group_latency_ms", 0.0), 0) + " ms");
  info.add("   leaving the laptop ", kDim);
  info.add(verdict == "idle" ? std::string("-") : fixed(sync.value("skew_ms", 0.0), 2) + " ms apart ●",
           style);
  info.fill_to(w - 1).add("│", kFaint);
  lines.push_back(std::move(info));
  lines.push_back(Line().add("╰", kFaint).fill_to(w - 1, "─", kFaint).add("╯", kFaint));
}

void output_block(std::vector<Line>& lines, const TuneOutput& o, bool selected, double scale,
                  double slowest_ms, std::size_t w) {
  const char* edge = selected ? kLag : kFaint;
  const char* mark = selected ? "▌ " : "  ";
  Line title;
  title.add(" ")
      .add(mark, edge)
      .add(clip(clean(o.name.empty() ? o.id : o.name), 32), selected ? kBold : kPlain);
  title.add("  " + clip(clean(o.id), 30), kDim);
  const std::string state = o.state.empty() ? "?" : o.state;
  const std::size_t right = cells(state) + 2 + (o.muted ? 7 : 0) + 1;
  title.fill_to(w > right ? w - right : 0);
  if (o.muted) title.add("MUTED  ", kWarn);
  title.add("● ", state_style(o.state)).add(state, kDim);
  lines.push_back(std::move(title));

  const std::string value = fixed(o.shown_ms(), 0) + " ms";
  const std::string note = o.target_ms ? "sending…" : lag_source_text(o.lag_source);
  const std::size_t tail = 10 + 2 + 22;  // value, gap, note
  const std::size_t bar = w > tail + 12 ? w - tail - 12 : 8;
  const auto filled = static_cast<std::size_t>(
      std::lround(std::clamp(o.shown_ms() / scale, 0.0, 1.0) * static_cast<double>(bar)));
  Line lag;
  lag.add(" ").add(mark, edge).add("lag   ", kDim);
  lag.add(repeat("━", filled), selected ? kLag : kLagIdle).add(repeat("─", bar - filled), kFaint);
  lag.add(std::string(10 - std::min<std::size_t>(10, value.size()), ' ') + value, selected ? kAccent : kBold);
  lag.add("  " + note, kDim);
  lines.push_back(std::move(lag));

  Line host;
  host.add(" ").add(mark, edge).add("host  ", kDim).add(sparkline(o.history, 16), kGood);
  host.add("  " + std::string(o.error_ms >= 0 ? "+" : "") + fixed(o.error_ms, 2) + " ms", kDim);
  host.add("   queued " + fixed(o.queued_ms, 0) + " ms", kDim);
  host.add("   held back " + fixed(std::max(0.0, slowest_ms - o.shown_ms()), 0) + " ms", kDim);
  host.add("   xruns " + std::to_string(o.xruns), o.xruns > 0 ? kWarn : kDim);
  lines.push_back(std::move(host));
  lines.emplace_back();
}

void footer(std::vector<Line>& lines, const TuneModel& m, double scale, std::size_t w) {
  lines.push_back(Line().add(" ").fill_to(w, "─", kFaint));
  Line steps;
  steps.add(" step ", kDim);
  for (std::size_t i = 0; i < 4; ++i) {
    const std::string label = fixed(TuneModel::kSteps[i], 0);
    const bool on = TuneModel::kSteps[i] == m.step_ms();
    steps.add(on ? " [" + label + "] " : "  " + label + "  ", on ? kAccent : kDim);
  }
  steps.add("ms", kDim).add("      bar: 0 to " + fixed(scale, 0) + " ms", kDim);
  lines.push_back(std::move(steps));
  Line keys;
  for (const auto& [key, what] : std::initializer_list<std::pair<const char*, const char*>>{{"←→", "lag"},
                                                                                            {"⇧←→", "×5"},
                                                                                            {"↑↓", "output"},
                                                                                            {"1-4", "step"},
                                                                                            {"m", "mute"},
                                                                                            {"s", "solo"},
                                                                                            {"0", "zero"},
                                                                                            {"u", "undo"},
                                                                                            {"c", "click"},
                                                                                            {"q", "quit"}}) {
    keys.add(" ").add(key, kBold).add(std::string(" ") + what + " ", kDim);
  }
  lines.push_back(std::move(keys));
  lines.push_back(Line()
                      .add(" Raise the lag of the output you hear ", kDim)
                      .add("last", kBold)
                      .add(" until both land together. Saved per device.", kDim));
  if (!m.message().empty()) lines.push_back(Line().add(" " + clean(m.message()), kWarn));
}

}  // namespace

double lag_bar_scale(const std::vector<TuneOutput>& outputs) {
  double top = 0.0;
  for (const auto& o : outputs) top = std::max(top, o.shown_ms());
  for (const double s : {100.0, 250.0, 500.0, 1000.0}) {
    if (top <= s * 0.9) return s;
  }
  return TuneModel::kMaxLagMs;
}

const char* lag_source_text(const std::string& source) {
  if (source == "cached") return "saved";
  if (source == "acoustic") return "measured";
  if (source == "delay_report") return "reported by the device";
  if (source == "database") return "from the device list";
  return "not set";
}

std::string render_tune(const TuneModel& m, int cols, int rows, bool color) {
  const auto width = static_cast<std::size_t>(std::clamp(cols, 1, 110));
  std::vector<Line> lines;
  header(lines, m, width);
  lines.emplace_back();
  const double scale = lag_bar_scale(m.outputs());
  double slowest = 0.0;
  for (const auto& o : m.outputs()) slowest = std::max(slowest, o.shown_ms());
  if (m.outputs().empty()) {
    lines.push_back(Line().add("  no outputs in the group: add some with 'huysyncctl group add ID'", kWarn));
    lines.emplace_back();
  }
  for (std::size_t i = 0; i < m.outputs().size(); ++i)
    output_block(lines, m.outputs()[i], i == m.selected(), scale, slowest, width);
  footer(lines, m, scale, width);

  std::string out;
  const auto limit = std::min(lines.size(), static_cast<std::size_t>(std::max(rows, 1)));
  for (std::size_t i = 0; i < limit; ++i) {
    out += lines[i].str(width, color);
    if (i + 1 < limit) out += "\n";
  }
  return out;
}

}  // namespace huysync::ctl
