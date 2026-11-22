#include "ui_widgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

#include <ftxui/dom/canvas.hpp>

namespace huysync::ctl {
namespace {

using ftxui::Color;
using ftxui::Element;
using ftxui::Elements;
using ftxui::text;

std::size_t cells(std::string_view s) {
  std::size_t n = 0;
  for (const char c : s) n += (static_cast<unsigned char>(c) & 0xC0U) != 0x80U ? 1U : 0U;
  return n;
}

std::string repeat(std::string_view glyph, int n) {
  std::string out;
  for (int i = 0; i < n; ++i) out += glyph;
  return out;
}

constexpr std::array<const char*, 8> kRising{"▁", "▂", "▃", "▄", "▅", "▆", "▇", "█"};
constexpr std::array<const char*, 8> kWidening{"▏", "▎", "▍", "▌", "▋", "▊", "▉", "█"};

const Color& zone(double db, const Palette& p) { return db < -18.0 ? p.good : db < -6.0 ? p.warn : p.bad; }

// Where on the frequency scale a label goes: under the first band at or above its frequency.
void place(std::string& scale, const std::vector<double>& hz, std::size_t pitch, double at,
           std::string_view label) {
  const auto it = std::lower_bound(hz.begin(), hz.end(), at);
  if (it == hz.end()) return;
  const std::size_t x = static_cast<std::size_t>(it - hz.begin()) * pitch;
  if (x + label.size() <= scale.size()) scale.replace(x, label.size(), label);
}

}  // namespace

namespace {

struct Rgb {
  std::uint8_t r, g, b;
};
struct ThemeColours {
  const char* name;
  Rgb value, label, rule, accent, ok, warn, bad, series;
};

// The same values as the web UI's themes (text, text3, a rule, accent, ok, warn, bad, s1).
constexpr std::array<ThemeColours, 6> kThemes{{
    {"dusk",
     {242, 243, 248},
     {147, 152, 172},
     {48, 51, 70},
     {165, 184, 255},
     {91, 228, 155},
     {255, 200, 87},
     {255, 122, 133},
     {127, 211, 255}},
    {"porcelain",
     {14, 18, 32},
     {89, 96, 117},
     {214, 218, 228},
     {47, 91, 234},
     {13, 127, 66},
     {143, 84, 0},
     {196, 43, 43},
     {31, 127, 201}},
    {"graphite",
     {245, 245, 247},
     {148, 148, 156},
     {52, 52, 58},
     {100, 210, 255},
     {48, 209, 88},
     {255, 214, 10},
     {255, 105, 97},
     {191, 140, 255}},
    {"moss",
     {238, 244, 239},
     {143, 162, 148},
     {40, 58, 47},
     {232, 200, 114},
     {123, 224, 165},
     {255, 184, 107},
     {255, 123, 123},
     {143, 211, 255}},
    {"ember",
     {251, 241, 236},
     {174, 151, 142},
     {66, 44, 37},
     {255, 159, 128},
     {110, 231, 168},
     {255, 209, 102},
     {255, 107, 129},
     {142, 201, 255}},
    {"sand",
     {28, 23, 18},
     {101, 91, 80},
     {222, 212, 198},
     {91, 71, 214},
     {15, 122, 70},
     {140, 82, 0},
     {191, 47, 47},
     {31, 120, 180}},
}};

const ThemeColours& theme_colours(std::string_view name) {
  for (const auto& t : kThemes) {
    if (name == t.name) return t;
  }
  return kThemes[0];
}

Color rgb(Rgb c, bool on) { return on ? Color::RGB(c.r, c.g, c.b) : Color(); }

}  // namespace

std::vector<std::string> palette_themes() {
  std::vector<std::string> out{"auto"};
  for (const auto& t : kThemes) out.emplace_back(t.name);
  return out;
}

std::string resolve_palette_theme(std::string_view theme, const char* colorfgbg) {
  if (theme != "auto") return std::string(theme_colours(theme).name);
  // COLORFGBG is "fg;bg" (sometimes "fg;x;bg"); a background of 7 or 15 is a light terminal.
  if (colorfgbg != nullptr) {
    const std::string_view v(colorfgbg);
    const auto at = v.rfind(';');
    const std::string_view bg = at == std::string_view::npos ? v : v.substr(at + 1);
    if (bg == "7" || bg == "15") return "porcelain";
  }
  return "dusk";
}

Palette::Palette(bool color, std::string_view theme) {
  const ThemeColours& t = theme_colours(resolve_palette_theme(theme, std::getenv("COLORFGBG")));
  value = rgb(t.value, color);
  accent = rgb(t.accent, color);
  lag = accent;
  good = rgb(t.ok, color);
  warn = rgb(t.warn, color);
  bad = rgb(t.bad, color);
  dim = rgb(t.label, color);
  faint = rgb(t.rule, color);
  low = rgb(t.series, color);
}

std::string fixed(double value, int decimals) {
  std::array<char, 32> buf{};
  std::snprintf(buf.data(), buf.size(), "%.*f", decimals, value);
  return buf.data();
}

std::string db_text(double db, double silent_db) {
  return (db <= silent_db ? std::string("-inf") : fixed(db, 1)) + " dB";
}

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
  if (width == 0) return {};
  std::string out;
  std::size_t n = 0;
  for (const char c : s) {
    const bool starts = (static_cast<unsigned char>(c) & 0xC0U) != 0x80U;
    if (starts && n + 1 >= width) break;
    n += starts ? 1U : 0U;
    out += c;
  }
  return out + "…";
}

std::string sparkline(const std::deque<double>& history, std::size_t width, double full_scale) {
  std::string out;
  const std::size_t skip = history.size() > width ? history.size() - width : 0;
  for (std::size_t i = skip; i < history.size(); ++i) {
    const double level = std::min(std::fabs(history[i]) / full_scale, 1.0);
    out += kRising[static_cast<std::size_t>(std::lround(level * 7.0))];
  }
  return std::string(width - (history.size() - skip), ' ') + out;
}

Element meter_bar(double level_db, double hold_db, int width, const Palette& p) {
  width = std::max(width, 1);
  const auto position = [width](double db) {
    return std::clamp((db - kMeterFloorDb) / -kMeterFloorDb, 0.0, 1.0) * width;
  };
  const auto eighths = static_cast<int>(std::lround(position(level_db) * 8.0));
  const int hold = hold_db > kMeterFloorDb ? std::min(width - 1, static_cast<int>(position(hold_db))) : -1;
  Elements out;
  for (int i = 0; i < width; ++i) {
    const double db = kMeterFloorDb - kMeterFloorDb * (i + 0.5) / width;
    const int fill = std::clamp(eighths - i * 8, 0, 8);
    if (fill > 0) {
      out.push_back(text(kWidening[static_cast<std::size_t>(fill - 1)]) | ftxui::color(zone(db, p)));
    } else if (i == hold) {
      out.push_back(text("│") | ftxui::color(zone(db, p)));
    } else {
      out.push_back(text("─") | ftxui::color(p.faint));
    }
  }
  return ftxui::hbox(std::move(out));
}

Element slider(double fraction, int width, Color fill, const Palette& p) {
  width = std::max(width, 2);
  const int knob = static_cast<int>(std::lround(std::clamp(fraction, 0.0, 1.0) * (width - 1)));
  return ftxui::hbox({text(repeat("━", knob)) | ftxui::color(fill),
                      text("●") | ftxui::bold | ftxui::color(fill),
                      text(repeat("─", width - 1 - knob)) | ftxui::color(p.faint)});
}

Element centre_slider(double value, int width, Color fill, const Palette& p) {
  width = std::max(width, 3) | 1;  // odd, so there is a cell in the middle
  const int centre = width / 2;
  const int knob = static_cast<int>(std::lround((std::clamp(value, -1.0, 1.0) + 1.0) / 2.0 * (width - 1)));
  Elements out;
  for (int i = 0; i < width; ++i) {
    if (i == knob) {
      out.push_back(text("●") | ftxui::bold | ftxui::color(fill));
    } else if (i == centre) {
      out.push_back(text("┼") | ftxui::color(p.dim));
    } else if ((i > centre && i < knob) || (i < centre && i > knob)) {
      out.push_back(text("━") | ftxui::color(fill));
    } else {
      out.push_back(text("─") | ftxui::color(p.faint));
    }
  }
  return ftxui::hbox(std::move(out));
}

Element spectrum(const std::vector<double>& db, const std::vector<double>& hz, int height, int bar,
                 const Palette& p) {
  height = std::max(height, 1);
  bar = std::clamp(bar, 1, 4);
  const auto pitch = static_cast<std::size_t>(bar) + 1;
  Elements rows;
  for (int r = height - 1; r >= 0; --r) {
    std::string row;
    for (const double level : db) {
      const double filled =
          std::clamp((level - kSpectrumFloorDb) / -kSpectrumFloorDb, 0.0, 1.0) * height * 8.0;
      // A silent band still shows its foot, so the scale is visible before anything plays.
      const int fill = std::clamp(static_cast<int>(std::lround(filled)) - r * 8, r == 0 ? 1 : 0, 8);
      const char* glyph = fill > 0 ? kRising[static_cast<std::size_t>(fill - 1)] : " ";
      row += repeat(glyph, bar) + " ";
    }
    const double at = (r + 0.5) / height;
    rows.push_back(text(row) | ftxui::color(at > 0.8 ? p.lag : at > 0.45 ? p.accent : p.low));
  }
  if (!hz.empty() && hz.size() == db.size()) {
    std::string scale(db.size() * pitch, ' ');
    place(scale, hz, pitch, 100.0, "100");
    place(scale, hz, pitch, 1000.0, "1k");
    place(scale, hz, pitch, 10000.0, "10k Hz");
    rows.push_back(text(scale) | ftxui::color(p.dim));
  }
  return ftxui::vbox(std::move(rows));
}

Element response_curve(const std::vector<double>& db, double top_db, double bottom_db, int height, int mark,
                       const Palette& p) {
  height = std::max(height, 2);
  const int w = static_cast<int>(db.size());
  const int h = height * 4;  // a braille cell is two dots wide and four high
  const auto y_of = [&](double level) {
    const double at = (top_db - std::clamp(level, bottom_db, top_db)) / (top_db - bottom_db);
    return std::clamp(static_cast<int>(std::lround(at * (h - 1))), 0, h - 1);
  };
  ftxui::Canvas c(w, h);
  const int zero = y_of(0.0);
  for (int x = 0; x < w; x += 2) c.DrawPoint(x, zero, true, p.faint);
  if (mark >= 0 && mark < w) {
    c.DrawPointLine(mark, zero, mark, y_of(db[static_cast<std::size_t>(mark)]), p.lag);
  }
  for (int x = 0; x < w; ++x) {
    const int y = y_of(db[static_cast<std::size_t>(x)]);
    if (x == 0) {
      c.DrawPoint(x, y, true, p.accent);
    } else {
      c.DrawPointLine(x - 1, y_of(db[static_cast<std::size_t>(x - 1)]), x, y, p.accent);
    }
  }
  return ftxui::canvas(std::move(c));
}

std::string hz_text(double hz) {
  if (hz < 1000.0) return fixed(hz, 0) + " Hz";
  return fixed(hz / 1000.0, hz < 10000.0 ? 2 : 1) + " kHz";
}

std::string lane_text(double error_ms, int width) {
  if (width < 5) return {};
  const int mid = width / 2;
  const double per = mid / 5.0;  // cells per millisecond
  std::string out;
  const auto at = static_cast<int>(std::lround(mid + std::clamp(error_ms, -5.4, 5.4) * per));
  const int knob = std::clamp(at, 0, width - 1);
  for (int i = 0; i < width; ++i) {
    if (i == knob) {
      out += "◉";
    } else if (i == mid) {
      out += "┼";
    } else {
      out += std::abs((i - mid) / per) <= 1.0 ? "━" : "─";
    }
  }
  if (error_ms > 5.0) out += "▸";
  if (error_ms < -5.0) out = "◂" + out;
  return out;
}

ftxui::Element sync_lane(double error_ms, int width, ftxui::Color off, const Palette& p) {
  using namespace ftxui;
  // Drawn piece by piece so the zone, the rest of the track and the knob each take their colour.
  const int mid = width / 2;
  const double per = mid / 5.0;
  const int knob =
      std::clamp(static_cast<int>(std::lround(mid + std::clamp(error_ms, -5.4, 5.4) * per)), 0, width - 1);
  Elements cells;
  if (error_ms < -5.0) cells.push_back(text("◂") | color(off));
  for (int i = 0; i < width; ++i) {
    const bool zone = std::abs((i - mid) / per) <= 1.0;
    if (i == knob) {
      cells.push_back(text("◉") | bold | color(std::abs(error_ms) > 1.0 ? off : p.value));
    } else if (i == mid) {
      cells.push_back(text("┼") | color(p.dim));
    } else {
      cells.push_back(text(zone ? "━" : "─") | color(zone ? p.good : p.faint));
    }
  }
  if (error_ms > 5.0) cells.push_back(text("▸") | color(off));
  return hbox(std::move(cells));
}

double spread_of(const std::vector<double>& errors_ms) {
  if (errors_ms.size() < 2) return 0.0;
  const auto [lo, hi] = std::minmax_element(errors_ms.begin(), errors_ms.end());
  return *hi - *lo;
}

ftxui::Element braille_halo(const std::vector<double>& errors_ms, ftxui::Color tone, int cols, int rows,
                            const Palette& p) {
  using namespace ftxui;
  const int w = cols * 2;
  const int h = rows * 4;
  Canvas c(w, h);
  // A terminal cell is about twice as tall as wide; a braille dot is square-ish: no correction needed
  // beyond keeping the rings inside the shorter side.
  const double cx = w / 2.0;
  const double cy = h - 2.0;  // the halo is the top half of a circle, sitting on the bottom
  const double outer = std::min(cx - 2.0, cy - 2.0);
  std::vector<double> sorted = errors_ms;
  std::sort(sorted.begin(), sorted.end());
  const double middle = sorted.empty() ? 0.0 : sorted[sorted.size() / 2];
  const auto n = errors_ms.size();
  const auto ring = [&](std::size_t i) {
    return n <= 1 ? outer * 0.7 : outer * (0.95 - 0.5 * static_cast<double>(i) / static_cast<double>(n - 1));
  };
  constexpr double kPi = 3.14159265358979323846;
  const auto put = [&](double r, double deg, const Color& col) {
    const double rad = deg * kPi / 180.0;
    c.DrawPoint(static_cast<int>(std::lround(cx + std::sin(rad) * r)),
                static_cast<int>(std::lround(cy - std::cos(rad) * r)), true, col);
  };
  for (std::size_t i = 0; i < n; ++i) {
    for (int a = -88; a <= 88; a += 4) put(ring(i), a, p.faint);
  }
  // The together zone: ±1 ms on the outer ring, as the beads would sit.
  const double zone = 75.0 * std::tanh(1.0 / 4.0);
  for (double a = -zone; a <= zone; a += 1.5) {
    put(outer + 1.5, a, p.good);
    put(outer + 2.5, a, p.good);
  }
  for (std::size_t i = 0; i < n; ++i) {
    const double deg = 75.0 * std::tanh(errors_ms[i] / 4.0);
    const Color col = std::abs(errors_ms[i] - middle) > 1.0 ? tone : p.value;
    for (int dy = -1; dy <= 1; ++dy) {
      for (int dx = -1; dx <= 1; ++dx) {
        const double rad = deg * kPi / 180.0;
        c.DrawPoint(static_cast<int>(std::lround(cx + std::sin(rad) * ring(i))) + dx,
                    static_cast<int>(std::lround(cy - std::cos(rad) * ring(i))) + dy, true, col);
      }
    }
  }
  return canvas(std::move(c));
}

ftxui::Element braille_spread(const std::deque<double>& spread_ms, int cols, int rows, double full_ms,
                              const Palette& p) {
  using namespace ftxui;
  const int w = cols * 2;
  const int h = rows * 4;
  Canvas c(w, h);
  const auto count = std::min<std::size_t>(spread_ms.size(), static_cast<std::size_t>(w));
  for (std::size_t k = 0; k < count; ++k) {
    const double v = std::clamp(spread_ms[spread_ms.size() - count + k], 0.0, full_ms);
    const int x = w - static_cast<int>(count) + static_cast<int>(k);
    const int top = h - 1 - static_cast<int>(std::lround(v / full_ms * (h - 1)));
    const Color col = v <= 1.0 ? p.good : v <= 3.0 ? p.warn : p.bad;
    for (int y = top; y < h; ++y) c.DrawPoint(x, y, true, y == top ? col : p.faint);
  }
  return canvas(std::move(c));
}

}  // namespace huysync::ctl
