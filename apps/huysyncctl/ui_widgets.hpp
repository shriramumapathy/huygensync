// The small drawn pieces of 'huysyncctl ui': level meters, sliders, a spectrum, a sparkline. Each is a pure
// function from numbers to an FTXUI element or a string.
// Thread-safety: none needed; no state. Not real-time safe.
#pragma once

#include <deque>
#include <string>
#include <string_view>
#include <vector>

#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/color.hpp>

#include "ui_theme.hpp"

namespace huysync::ctl {

// The colours of the interface, by role, in one of the Glaze themes the web UI has (apps/webui/src/ui/
// themes.ts): values bright, labels quiet, rules faint, the accent only on what the keys are changing, and
// green, amber and red only for state. 24-bit colours; FTXUI brings them down to what the terminal shows.
// Without colour every one is the terminal's own foreground.
struct Palette {
  // `theme`: an accent of the web UI (sand, glacier, lilac, sage, rose, graphite), alone (dark or light as
  // the terminal is) or with -dark or -light; auto is sand. The names before U20 are still taken.
  explicit Palette(bool color, std::string_view theme = "auto");
  ftxui::Color value;   // numbers and names: the answer
  ftxui::Color accent;  // the current tab, the selection, the value the keys change
  ftxui::Color lag;     // the lag being tuned: it is what the keys change, so the accent
  ftxui::Color good;
  ftxui::Color warn;
  ftxui::Color bad;
  ftxui::Color dim;    // labels, units, hints
  ftxui::Color faint;  // rules and empty tracks
  ftxui::Color low;    // the spectrum: the first output's series colour
  ftxui::Color base;   // the background: text on the accent (the current tab) is drawn in it
};

// The theme names and their colours: ui_theme.hpp.

inline constexpr double kMeterFloorDb = -60.0;
inline constexpr double kSpectrumFloorDb = -80.0;

std::string fixed(double value, int decimals);
// "-12.3 dB", or "-inf dB" at or below `silent_db`.
std::string db_text(double db, double silent_db = kMeterFloorDb);
// Device names and ids come from outside: control characters never reach the terminal.
std::string clean(std::string_view text);
// `text` cut to `width` cells with an ellipsis; every glyph drawn here is one cell wide.
std::string clip(std::string_view text, std::size_t width);
// The newest `width` values as bars; `full_scale` is the magnitude that fills a cell.
std::string sparkline(const std::deque<double>& history, std::size_t width, double full_scale);

// A level from kMeterFloorDb to 0 dBFS, green, yellow and red by height, with a mark at `hold_db`.
ftxui::Element meter_bar(double level_db, double hold_db, int width, const Palette& p);
// A knob at `fraction` (0..1) of a track, the part before it filled.
ftxui::Element slider(double fraction, int width, ftxui::Color fill, const Palette& p);
// A knob at `value` (-1..1) of a track with its centre marked, filled from the centre to the knob.
ftxui::Element centre_slider(double value, int width, ftxui::Color fill, const Palette& p);
// One bar per band from kSpectrumFloorDb to 0 dB, `height` rows and `bar` cells wide with a gap after it,
// with a frequency scale under it when `hz` has the bands' centres.
ftxui::Element spectrum(const std::vector<double>& db, const std::vector<double>& hz, int height, int bar,
                        const Palette& p);
// A frequency response as a line: `db` has two values per cell of width, lowest frequency first, drawn
// between `top_db` and `bottom_db` with the 0 dB line under it. `mark` is the index into `db` of a
// frequency to point at, or -1.
ftxui::Element response_curve(const std::vector<double>& db, double top_db, double bottom_db, int height,
                              int mark, const Palette& p);
// "250 Hz", "1.25 kHz".
std::string hz_text(double hz);

// A sync lane: -5 ms to +5 ms across `width` cells, the together zone (±1 ms) heavier, the middle marked,
// the speaker's error as ◉, and an arrow at the end past ±5 ms. Pure, so the frame can be checked.
std::string lane_text(double error_ms, int width);
ftxui::Element sync_lane(double error_ms, int width, ftxui::Color off, const Palette& p);
// The halo in braille: a ring per speaker, a bead turned by its error (75° · tanh(error / 4 ms)), the
// together zone at the top; beads more than 1 ms from the middle speaker in `tone`. `cols` x `rows` cells.
ftxui::Element braille_halo(const std::vector<double>& errors_ms, ftxui::Color tone, int cols, int rows,
                            const Palette& p);
// The spread over time as braille columns, the newest at the right, 0 to `full_ms` bottom to top.
ftxui::Element braille_spread(const std::deque<double>& spread_ms, int cols, int rows, double full_ms,
                              const Palette& p);
// How far apart the speakers are: the largest error minus the smallest.
double spread_of(const std::vector<double>& errors_ms);

}  // namespace huysync::ctl
