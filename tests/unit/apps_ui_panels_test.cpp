// 'huysyncctl ui': the command line (every CLI command), the Room and System screens, zone switching.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>

#include <ftxui/screen/screen.hpp>

#include "cli.hpp"
#include "ui_model.hpp"
#include "ui_view.hpp"

using namespace huysync;
using namespace huysync::ctl;
using api::Json;

namespace {

bool has_request(const std::vector<TuneRequest>& rs, const std::string& method) {
  return std::any_of(rs.begin(), rs.end(), [&](const TuneRequest& r) { return r.method == method; });
}
const TuneRequest* find(const std::vector<TuneRequest>& rs, const std::string& method) {
  const auto it =
      std::find_if(rs.begin(), rs.end(), [&](const TuneRequest& r) { return r.method == method; });
  return it == rs.end() ? nullptr : &*it;
}
// Answers every request as the daemon would with `results` (by method), or with an empty object.
void answer(UiModel& m, const std::vector<TuneRequest>& rs, const std::map<std::string, Json>& results = {}) {
  for (const auto& r : rs) {
    m.on_reply(r, "", 0);
    const auto it = results.find(r.method);
    m.on_result(r, it == results.end() ? Json::object() : it->second);
  }
}
std::string drawn(const UiModel& m, int cols = 110, int rows = 40) {
  UiHits hits;
  auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(cols), ftxui::Dimension::Fixed(rows));
  hits.width = cols;
  ftxui::Render(screen, render_ui(m, Palette(false), hits));
  // The characters only, row by row: what a person reads.
  std::string out;
  for (int y = 0; y < rows; ++y) {
    for (int x = 0; x < cols; ++x) {
      const auto& c = screen.PixelAt(x, y).character;
      out += c.empty() ? " " : c;
    }
    out += "\n";
  }
  return out;
}

}  // namespace

TEST_CASE("ui_panels_01_the_command_line_sends_what_the_cli_would", "[apps][ui]") {
  UiModel m;
  m.on_input(":zone create kitchen\r");
  auto rs = m.take_requests(0);
  const auto* r = find(rs, "zone.create");
  REQUIRE(r != nullptr);
  REQUIRE(r->params["name"] == "kitchen");
  answer(m, rs, {{"zone.create", Json{{"created", "kitchen"}}}});
  REQUIRE_FALSE(m.command().output().empty());
  // While it is open, keys are the line's: q types a q, it does not quit.
  m.on_input(":scene save \"Late night\"\r");
  rs = m.take_requests(0);
  REQUIRE(find(rs, "scene.save")->params["name"] == "Late night");
  REQUIRE_FALSE(m.quit());
  m.on_input(":quality best\r");
  REQUIRE(find(m.take_requests(0), "engine.set_resampler_quality")->params["quality"] == "best");
  // A refusal, and a mistake, are shown; the line closes either way.
  m.on_input(":room apply\r");
  rs = m.take_requests(0);
  m.on_reply(rs[0], "the room has not been measured", 0);
  REQUIRE(m.command().output().front().find("not been measured") != std::string::npos);
  m.on_input(":frobnicate\r");
  REQUIRE(m.take_requests(0).empty());
  REQUIRE_FALSE(m.command().output().empty());
  REQUIRE_FALSE(m.command().active());
  m.on_input("\x1b");  // Esc closes the output
  REQUIRE(m.command().output().empty());
}

TEST_CASE("ui_panels_02_completion_history_and_editing", "[apps][ui]") {
  UiModel m;
  m.on_input(":calib\t");
  REQUIRE(m.command().text() == "calibrate ");
  m.on_input(
      "x\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f\x7f");  // backspace past the start does nothing more
  REQUIRE(m.command().text().empty());
  m.on_input("s\t");  // several: listed
  REQUIRE(m.command().output().size() == 1);
  REQUIRE(m.command().output()[0].find("scene") != std::string::npos);
  m.on_input("\x1b:night on\r");
  (void)m.take_requests(0);
  m.on_input(":\x1b[A");
  REQUIRE(m.command().text() == "night on");
  m.on_input("\x1b");
  REQUIRE_FALSE(m.command().active());
  // Commands every interface needs are in the completion list.
  for (const char* c : {"calibrate", "room", "scene", "zone", "takeover", "doctor", "codec", "use", "help"}) {
    INFO(c);
    REQUIRE(std::count(CommandLine::commands().begin(), CommandLine::commands().end(), std::string(c)) == 1);
  }
  REQUIRE(CommandLine::split(R"(a "b c"  d "")") == std::vector<std::string>{"a", "b c", "d", ""});
}

TEST_CASE("ui_panels_03_room_screen_reads_and_acts", "[apps][ui]") {
  UiModel m;
  m.update(Json{{"devices", Json::array({Json{{"id", "spk0"}, {"name", "Left"}}})}}, 0);
  m.on_input("\x1b[15~");  // F5
  REQUIRE(m.screen() == UiScreen::kRoom);
  auto rs = m.take_requests(0);
  REQUIRE(has_request(rs, "calibration.report"));
  REQUIRE(has_request(rs, "room.proposal"));
  for (const auto& r : rs) {
    if (r.method == "room.proposal") m.on_reply(r, "the room has not been measured", 0);
  }
  REQUIRE(m.room().block("room.proposal").front().find("press m") != std::string::npos);
  m.on_input("v");
  REQUIRE(find(m.take_requests(0), "calibration.verify")->params["id"] == "spk0");
  m.on_input("m");
  REQUIRE(has_request(m.take_requests(0), "room.measure"));
  m.on_event(Json{{"type", "job"}, {"kind", "room"}, {"job", 4}, {"state", "running"}, {"progress", 0.5}});
  REQUIRE(m.room().running_job() == 4);
  m.on_input("x");
  REQUIRE(find(m.take_requests(0), "calibration.cancel")->params["job"] == 4);
  m.on_event(Json{{"type", "job"}, {"kind", "room"}, {"job", 4}, {"state", "done"}});
  REQUIRE(m.room().running_job() == 0);
  REQUIRE(has_request(m.take_requests(0), "room.proposal"));  // read again after the job
  m.on_input("a");
  REQUIRE(has_request(m.take_requests(0), "room.apply"));
  m.on_input("u");
  REQUIRE(has_request(m.take_requests(0), "room.undo"));
  m.on_input("c");
  REQUIRE(has_request(m.take_requests(0), "calibration.start"));
  REQUIRE(drawn(m).find("Room correction") != std::string::npos);
}

TEST_CASE("ui_panels_04_system_screen_steps_settings_and_zones", "[apps][ui]") {
  UiModel m;
  m.on_input("\x1b[18~");  // F7
  REQUIRE(m.screen() == UiScreen::kSettings);
  auto rs = m.take_requests(0);
  for (const char* r : {"system.doctor", "ownership.get", "zone.list", "source.list", "engine.status"}) {
    INFO(r);
    REQUIRE(has_request(rs, r));
  }
  answer(m, rs,
         {{"state.get", Json{{"engine", {{"latency_mode", "balanced"}, {"resampler_quality", "best"}}},
                             {"ownership", {{"jack_route", "auto"}}}}},
          {"zone.list", Json{{"zones", Json::array({Json{{"name", "kitchen"}}, Json{{"name", "main"}}})}}},
          {"system.doctor", Json{{"findings", Json::array()}, {"ok", true}}}});
  REQUIRE(m.system_panel().latency_mode() == "balanced");
  m.on_input("l");
  REQUIRE(find(m.take_requests(0), "engine.set_latency_mode")->params["mode"] == "safe");
  m.on_input("e");
  REQUIRE(find(m.take_requests(0), "engine.set_resampler_quality")->params["quality"] == "fast");
  REQUIRE(m.system_panel().jack_route() == "auto");
  m.on_input("j");
  REQUIRE(find(m.take_requests(0), "ownership.set_jack_route")->params["route"] == "speakers");
  REQUIRE(drawn(m).find("● speakers") != std::string::npos);  // the choice in front, lit
  m.on_input("t");
  REQUIRE(has_request(m.take_requests(0), "ownership.takeover"));
  m.on_input("g");
  REQUIRE(has_request(m.take_requests(0), "ownership.release"));
  m.on_input("s");
  REQUIRE(has_request(m.take_requests(0), "source.stop"));
  // w asks for the next zone; the loop points the link at it and starts over there.
  m.on_input("w");
  const auto z = m.take_zone();
  REQUIRE(z == std::optional<std::string>("kitchen"));
  m.enter_zone(*z);
  REQUIRE(m.zone() == "kitchen");
  REQUIRE(m.screen() == UiScreen::kSettings);
  REQUIRE(m.system_panel().zone() == "kitchen");
  REQUIRE(has_request(m.take_requests(0), "zone.list"));  // the screen reads the new zone
  const std::string d = drawn(m);
  REQUIRE(d.find(" kitchen  ·  ") != std::string::npos);  // the zone line names the zone
  REQUIRE(d.find("Health") != std::string::npos);
  // And from the command line.
  m.on_input(":use main\r");
  REQUIRE(m.take_zone() == std::optional<std::string>("main"));
  m.on_input(":use Not A Zone\r");
  REQUIRE_FALSE(m.take_zone());
}

TEST_CASE("ui_panels_05_every_screen_draws_in_80_columns_with_the_command_line_open", "[apps][ui][view]") {
  UiModel m;
  m.update(Json{{"devices", Json::array({Json{{"id", "spk0"}}})}}, 0);
  m.on_input(":help\r");
  for (const char* key : {"\x1bOP", "\x1bOP\r", "\x1b[15~", "\x1bOR", "\x1bOQ", "\x1bOS", "\x1b[17~"}) {
    m.on_input(key);
    m.on_input(":zo");
    const std::string d = drawn(m, 80, 24);
    REQUIRE(d.find(":zo") != std::string::npos);
    REQUIRE(d.find("Enter") != std::string::npos);
    m.on_input("\x1b");
  }
}

TEST_CASE("ui_panels_06_themes_resolve_and_auto_follows_a_light_terminal", "[apps][ui]") {
  // The web's accents, dark or light as the terminal is (COLORFGBG), or as asked.
  REQUIRE(ctl::resolve_palette_theme("auto", nullptr) == "sand-dark");
  REQUIRE(ctl::resolve_palette_theme("auto", "0;15") == "sand-light");
  REQUIRE(ctl::resolve_palette_theme("auto", "15;default;7") == "sand-light");
  REQUIRE(ctl::resolve_palette_theme("auto", "15;0") == "sand-dark");
  REQUIRE(ctl::resolve_palette_theme("glacier", "0;15") == "glacier-light");
  REQUIRE(ctl::resolve_palette_theme("lilac-dark", "0;15") == "lilac-dark");
  REQUIRE(ctl::resolve_palette_theme("nonsense", nullptr) == "sand-dark");
  // The names before U20 still work.
  REQUIRE(ctl::resolve_palette_theme("dusk", nullptr) == "glacier-dark");
  REQUIRE(ctl::resolve_palette_theme("porcelain", nullptr) == "sand-light");
  REQUIRE(ctl::palette_themes().size() == 1 + 6 * 3 + 4);  // auto, 6 accents x3, 4 old names not taken
  UiModel m;
  m.on_input(":theme porcelain\r");
  REQUIRE(m.take_theme() == std::optional<std::string>("porcelain"));
  m.on_input(":theme plaid\r");
  REQUIRE_FALSE(m.take_theme());
  REQUIRE(ctl::valid_ui_theme("moss"));
  REQUIRE_FALSE(ctl::valid_ui_theme("plaid"));
  // The roles differ where they must: a value is not a label, the accent is not a state.
  for (const auto& name : ctl::palette_themes()) {
    const Palette p(true, name);
    INFO(name);
    REQUIRE(p.value != p.dim);
    REQUIRE(p.accent != p.good);
    REQUIRE(p.lag == p.accent);
  }
}
