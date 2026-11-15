#include "ui_widgets.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

#include <ftxui/dom/canvas.hpp>

namespace huysync::ctl {
namespace {

using ftxui::Color;
using ftxui::Element;
using ftxui::Elements;
using ftxui::text;

Color c256(int index, bool on) { return on ? Color(static_cast<Color::Palette256>(index)) : Color(); }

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

Palette::Palette(bool color)
    : accent(c256(87, color)),
      lag(c256(213, color)),
      good(c256(114, color)),
      warn(c256(221, color)),
      bad(c256(203, color)),
      dim(c256(244, color)),
      faint(c256(238, color)),
      low(c256(38, color)) {}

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

}  // namespace huysync::ctl
