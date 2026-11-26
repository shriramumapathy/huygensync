// 'huysyncctl ui': the drawing. A UiModel in, an FTXUI element out, plus where on the screen the things a
// pointer can act on ended up. Pure: no terminal, so a test renders it into a screen of a fixed size.
// Thread-safety: none; one thread. Not real-time safe.
#pragma once

#include <array>
#include <vector>

#include <ftxui/component/mouse.hpp>
#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/box.hpp>

#include "ui_model.hpp"
#include "ui_widgets.hpp"

namespace huysync::ctl {

// Filled in when the element from render_ui is rendered; a box nothing was drawn for contains no cell.
struct UiHits {
  // Set by the caller before rendering: the terminal's width in columns, which picks the layout (two columns
  // from 130, one below; compact under 90).
  int width = 160;
  std::array<ftxui::Box, kUiTabs> tabs;
  std::vector<ftxui::Box> outputs;  // one per output, on the screen that is shown
  std::array<ftxui::Box, kMixControls> controls;
  std::vector<ftxui::Box> bands;    // the rows of the equaliser on the EQ screen
  std::vector<ftxui::Box> devices;  // the rows of the Devices screen
  ftxui::Box master;
};

// `hits` must outlive the element: rendering it writes the boxes.
ftxui::Element render_ui(const UiModel& model, const Palette& palette, UiHits& hits);

// A click selects what is under it; the wheel adjusts it. True when the model was changed.
bool on_mouse(UiModel& model, const UiHits& hits, const ftxui::Mouse& mouse);

}  // namespace huysync::ctl
