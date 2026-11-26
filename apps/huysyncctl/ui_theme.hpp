// The terminal interface's colours: the web UI's six accents, each dark or light. No terminal library here,
// so the CLI can check a theme's name. Pure. Thread-safety: none needed.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace huysync::ctl {

struct Rgb {
  std::uint8_t r, g, b;
};

struct ThemeColours {
  std::string name;  // as resolved: "sand-dark"
  Rgb value, label, rule, accent, ok, warn, bad, series, base;
};

// The theme names taken: auto, each accent alone and with -dark or -light, and the names before U20.
std::vector<std::string> palette_themes();
// The theme as drawn, e.g. "sand-dark": auto and a bare accent take light when COLORFGBG says the terminal
// is light, dark otherwise; an unknown name is sand.
std::string resolve_palette_theme(std::string_view theme, const char* colorfgbg);
// The colours of a resolved name.
ThemeColours theme_colours(std::string_view resolved);

}  // namespace huysync::ctl
