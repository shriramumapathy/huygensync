// Pieces shared by the screens of 'huysyncctl ui'. Not used outside the view.
#pragma once

#include <string>

#include "ui_view.hpp"

namespace huysync::ctl::view {

ftxui::Element label(std::string text, const Palette& p);
// `e` in exactly `width` cells.
ftxui::Element cell(ftxui::Element e, int width);
ftxui::Element right(std::string text, int width);
// A titled box whose frame stays in the background.
ftxui::Element panel(const std::string& title, ftxui::Element content, const Palette& p);
// The bar at the left of the selected output.
ftxui::Element marker(bool selected, const Palette& p);
ftxui::Element state_dot(const std::string& state, const Palette& p);
ftxui::Element keys(std::initializer_list<std::pair<std::string_view, std::string_view>> pairs,
                    const Palette& p);
std::string shown_name(const std::string& name, const std::string& id, std::size_t width);
std::string signed_fixed(double value, int decimals);
// Where a gain sits on a volume slider: silence at 0, +12 dB at 1.
double volume_fraction(double gain);
std::string volume_text(double gain);

ftxui::Element now_screen(const UiModel& m, const Palette& p, UiHits& hits);
ftxui::Element mixer_screen(const UiModel& m, const Palette& p, UiHits& hits);
// The selected speaker's details (Enter on Now): the mixer, with its meter and spectrum.
ftxui::Element details_screen(const UiModel& m, const Palette& p, UiHits& hits);
// Sound: the equalizer, then the scenes and what listening has on.
ftxui::Element sound_screen(const UiModel& m, const Palette& p, UiHits& hits);
ftxui::Element tune_screen(const UiModel& m, const Palette& p, UiHits& hits);
ftxui::Element eq_screen(const UiModel& m, const Palette& p, UiHits& hits);
ftxui::Element devices_screen(const UiModel& m, const Palette& p, UiHits& hits);
ftxui::Element room_screen(const UiModel& m, const Palette& p, UiHits& hits);
ftxui::Element system_screen(const UiModel& m, const Palette& p);
ftxui::Element watch_screen(const UiModel& m, const Palette& p);
// A section's further actions (o): its list, an action's form, or the reply.
ftxui::Element form_area(const FormModel& f, const std::string& section, const Palette& p);
// Lines of text in a titled panel; `empty` while there are none.
ftxui::Element text_panel(const std::string& title, const std::vector<std::string>& lines, const char* empty,
                          const Palette& p);

}  // namespace huysync::ctl::view
