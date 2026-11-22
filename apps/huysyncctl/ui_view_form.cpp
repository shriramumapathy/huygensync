// 'huysyncctl ui', a section's further actions (o): the list, an action's form, and its reply, over the
// bottom of the screen like the command line.
#include "ui_view_parts.hpp"

namespace huysync::ctl::view {

using namespace ftxui;

Element form_area(const FormModel& f, const std::string& section, const Palette& p) {
  if (!f.open()) return text("");
  if (f.listing()) {
    Elements rows;
    for (std::size_t i = 0; i < f.actions().size(); ++i) {
      const FormAction& a = f.actions()[i];
      const bool on = i == f.picked();
      rows.push_back(hbox({marker(on, p), text(std::string("[") + a.key + "] ") | bold | color(p.accent),
                           text(a.label) | (on ? bold : nothing), filler(), label(a.method + " ", p)}));
    }
    rows.push_back(label(" a letter or Enter picks, Esc closes", p));
    return panel("More in " + section, vbox(std::move(rows)), p);
  }
  if (f.form()) {
    const FormAction& a = *f.form();
    Elements rows;
    for (std::size_t i = 0; i < a.fields.size(); ++i) {
      const FormField& field = a.fields[i];
      const bool on = i == f.field();
      Element value = field.kind == FieldKind::kChoice ? text("‹ " + field.value + " ›")
                                                       : text(clean(field.value) + (on ? "▏" : ""));
      rows.push_back(hbox({marker(on, p), cell(label(field.label + (field.optional ? "" : " *"), p), 44),
                           std::move(value) | color(on ? p.accent : p.value)}));
    }
    if (a.fields.empty()) rows.push_back(label("  nothing to fill in", p));
    if (f.confirming())
      rows.push_back(text("  Enter again to " + a.label + "; any other key keeps it") | color(p.warn));
    if (!f.error().empty()) rows.push_back(text("  " + clean(f.error())) | color(p.warn));
    rows.push_back(label(" Tab next  ←→ a choice  Enter send  Esc close", p));
    return panel(a.label + " · " + a.method, vbox(std::move(rows)), p);
  }
  Elements lines;
  constexpr std::size_t kShown = 9;
  for (std::size_t i = 0; i < f.result().size() && i < kShown; ++i)
    lines.push_back(text(" " + clean(f.result()[i])));
  if (f.result().size() > kShown)
    lines.push_back(label(" … " + std::to_string(f.result().size() - kShown) + " more lines", p));
  lines.push_back(label(" any key closes", p));
  return panel(f.title(), vbox(std::move(lines)), p);
}

}  // namespace huysync::ctl::view
