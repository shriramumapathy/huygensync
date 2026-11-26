// 'huysyncctl ui', Watch: the video open (what it is, where it stands, playing or not), where its picture
// plays, and that place's picture delay.
#include <cmath>

#include "ui_view_parts.hpp"

namespace huysync::ctl::view {
namespace {

using namespace ftxui;

// 1:02:03, or 2:03 under an hour.
std::string clock_text(double s) {
  const auto t = static_cast<long>(std::max(0.0, std::floor(s)));
  const long h = t / 3600;
  const long m = (t / 60) % 60;
  const long sec = t % 60;
  char buf[32];
  if (h > 0)
    std::snprintf(buf, sizeof(buf), "%ld:%02ld:%02ld", h, m, sec);
  else
    std::snprintf(buf, sizeof(buf), "%ld:%02ld", m, sec);
  return buf;
}

// What the file is, in words: 1080p H.264, the sound's codec, the length.
std::string about_video(const api::Json& st) {
  const api::Json v = json_object(st, "video");
  std::string out;
  const auto h = static_cast<int>(json_number(v, "height"));
  if (h > 0) out += std::to_string(h) + "p ";
  std::string codec = json_text(v, "codec");
  for (auto& c : codec) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  out += codec;
  if (const std::string a = json_text(st, "audio_codec"); !a.empty()) {
    std::string up = a;
    for (auto& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    out += "  ·  sound " + up;
  }
  return out;
}

Element where_it_plays(const WatchModel& w, const Palette& p) {
  const std::string current =
      json_text(w.state(), "target").empty() ? "screen" : json_text(w.state(), "target");
  const api::Json delays = json_object(w.state(), "picture_delay_ms");
  Elements rows;
  for (const auto& t : w.targets()) {
    if (!t.is_object()) continue;
    const std::string id = json_text(t, "id");
    const bool on = id == current;
    rows.push_back(hbox(
        {text(on ? " ● " : " ○ ") | color(on ? p.accent : p.dim),
         text(clip(clean(json_text(t, "name")), 34)) | (on ? bold : nothing) | color(p.value) |
             size(WIDTH, EQUAL, 36),
         label(clip(clean(json_text(t, "medium")), 60), p), filler(),
         on ? label("picture delay ", p) : text(""),
         on ? text(fixed(json_number(delays, id.c_str()), 0) + " ms ") | bold | color(p.accent) : text("")}));
  }
  if (w.targets().empty()) rows.push_back(label(" Looking for screens and TVs…", p));
  if (w.targets().size() <= 1)
    rows.push_back(
        label(" No TV answered on this network yet: one with Chromecast built in or DLNA appears here "
              "when it is on.",
              p));
  return panel("Picture on", vbox(std::move(rows)), p);
}

}  // namespace

Element watch_screen(const UiModel& m, const Palette& p) {
  const WatchModel& w = m.watch();
  const api::Json& st = w.state();
  Elements out;
  const bool open =
      st.is_object() && st.contains("open") && st["open"].is_boolean() && st["open"].get<bool>();
  if (st.contains("available") && st["available"].is_boolean() && !st["available"].get<bool>()) {
    out.push_back(panel("Watch", label(" This daemon was built without video support (FFmpeg).", p), p));
    return vbox(std::move(out));
  }
  if (!open) {
    out.push_back(panel(
        "Watch",
        vbox({text(" Watch a film, hear it everywhere") | bold | color(p.value),
              label(" The picture plays on a TV or a screen; the sound plays on every speaker, and they stay "
                    "together.",
                    p),
              text(""), hbox({text(" w") | bold | color(p.accent), label("  open a video by its path", p)})}),
        p));
  } else {
    const double length = json_number(st, "duration_s");
    const double at = w.playing() ? w.position_s() : json_number(st, "paused_at", w.position_s());
    const bool ended = st.contains("ended") && st["ended"].is_boolean() && st["ended"].get<bool>();
    const bool starting =
        st.contains("starting") && st["starting"].is_boolean() && st["starting"].get<bool>();
    const std::string state = ended         ? "✓ finished"
                              : starting    ? "… starting"
                              : w.playing() ? "▶ playing"
                                            : "❚❚ paused";
    const Color state_colour = ended ? p.dim : w.playing() ? p.good : p.value;
    out.push_back(
        panel("Watching",
              vbox({hbox({text(" " + clip(clean(json_text(st, "title")), 70)) | bold | color(p.value),
                          filler(), text(state + " ") | bold | color(state_colour)}),
                    label(" " + about_video(st), p), text(""),
                    hbox({text(" " + clock_text(at) + " ") | color(p.value),
                          slider(length > 0 ? at / length : 0.0, 60, p.accent, p) | flex,
                          text(" " + (length > 0 ? clock_text(length) : std::string("--:--")) + " ") |
                              color(p.dim)})}),
              p));
  }
  out.push_back(text(""));
  out.push_back(where_it_plays(w, p));
  if (const std::string problem = json_text(st, "problem"); !problem.empty())
    out.push_back(text(" " + clean(problem)) | color(p.warn));
  return vbox(std::move(out));
}

}  // namespace huysync::ctl::view
