#include "ui_theme.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace huysync::ctl {
namespace {

// The web UI's themes (apps/webui/src/ui/themes.ts): six accents, each dark or light, over one neutral base
// per mode. The web's translucent greys are given here as what they show over its base (#0B0C10 dark,
// #EDEEF2 light); the rule is a little stronger, since a terminal has no shadows to set cards apart.
struct Accent {
  const char* name;
  Rgb dark, dark_series, dark_warn, light, light_series, light_warn;
};
constexpr std::array<Accent, 6> kAccents{{
    {"sand",
     {220, 199, 162},
     {185, 160, 120},
     {240, 154, 114},
     {134, 101, 46},
     {179, 148, 98},
     {163, 72, 32}},
    {"glacier",
     {142, 198, 236},
     {106, 159, 196},
     {230, 190, 122},
     {47, 110, 158},
     {107, 156, 194},
     {142, 90, 6}},
    {"lilac",
     {195, 179, 238},
     {152, 134, 204},
     {230, 190, 122},
     {106, 85, 184},
     {154, 138, 214},
     {142, 90, 6}},
    {"sage", {180, 203, 168}, {142, 168, 132}, {230, 190, 122}, {76, 110, 66}, {134, 162, 123}, {142, 90, 6}},
    {"rose", {227, 176, 184}, {188, 138, 147}, {230, 190, 122}, {152, 70, 87}, {196, 134, 145}, {142, 90, 6}},
    {"graphite",
     {212, 215, 222},
     {158, 163, 176},
     {230, 190, 122},
     {58, 63, 78},
     {125, 130, 148},
     {142, 90, 6}},
}};
// The names before U20, kept so a saved --theme or HUYSYNC_THEME still works.
constexpr std::array<std::pair<const char*, const char*>, 6> kOldNames{{{"dusk", "glacier-dark"},
                                                                        {"porcelain", "sand-light"},
                                                                        {"moss", "sage-dark"},
                                                                        {"ember", "rose-dark"},
                                                                        {"sand", "sand"},
                                                                        {"graphite", "graphite"}}};

}  // namespace

ThemeColours theme_colours(std::string_view name) {
  const bool light = name.ends_with("-light");
  const std::string_view accent = name.substr(0, name.find('-'));
  const Accent* a = &kAccents[0];
  for (const auto& c : kAccents) {
    if (accent == c.name) a = &c;
  }
  ThemeColours t;
  t.name = std::string(a->name) + (light ? "-light" : "-dark");
  if (light) {
    t = {t.name,        {21, 22, 28},  {103, 104, 109}, {202, 203, 208}, a->light,
         {26, 108, 72}, a->light_warn, {178, 58, 49},   a->light_series, {237, 238, 242}};
  } else {
    t = {t.name,          {242, 243, 246}, {150, 152, 160}, {45, 46, 50},   a->dark,
         {134, 212, 174}, a->dark_warn,    {240, 140, 132}, a->dark_series, {11, 12, 16}};
  }
  return t;
}

std::vector<std::string> palette_themes() {
  std::vector<std::string> out{"auto"};
  for (const auto& a : kAccents) {
    out.emplace_back(a.name);
    out.emplace_back(std::string(a.name) + "-dark");
    out.emplace_back(std::string(a.name) + "-light");
  }
  for (const auto& [old, now] : kOldNames) {
    if (std::find(out.begin(), out.end(), old) == out.end()) out.emplace_back(old);
  }
  return out;
}

// "auto" or an accent alone take the terminal's own brightness from COLORFGBG ("fg;bg", sometimes
// "fg;x;bg": a background of 7 or 15 is light); "sand-light" and the like are taken as they are.
std::string resolve_palette_theme(std::string_view theme, const char* colorfgbg) {
  std::string name(theme);
  for (const auto& [old, now] : kOldNames) {
    if (theme == old) name = now;
  }
  if (name == "auto") name = "sand";
  bool known = false;
  for (const auto& a : kAccents) known = known || name.substr(0, name.find('-')) == a.name;
  if (!known) name = "sand";
  if (name.ends_with("-dark") || name.ends_with("-light")) return theme_colours(name).name;
  bool light = false;
  if (colorfgbg != nullptr) {
    const std::string_view v(colorfgbg);
    const auto at = v.rfind(';');
    const std::string_view bg = at == std::string_view::npos ? v : v.substr(at + 1);
    light = bg == "7" || bg == "15";
  }
  return name + (light ? "-light" : "-dark");
}

}  // namespace huysync::ctl
