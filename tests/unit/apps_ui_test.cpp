// 'huysyncctl ui': the model (telemetry and keys in, requests out) and the view rendered into a screen of a
// fixed size. No terminal and no daemon; tests/integration/ui_pty_test.cpp has those.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <ftxui/screen/screen.hpp>

#include "ui_model.hpp"
#include "ui_view.hpp"

using namespace huysync;
using api::Json;
using Catch::Approx;
using ctl::MixControl;
using ctl::UiModel;
using ctl::UiScreen;

namespace {

Json device(const char* id, const char* name, double gain = 1.0) {
  return Json{{"id", id},
              {"name", name},
              {"state", "locked"},
              {"sync_error_ms", 0.4},
              {"trim_ppm", 12.5},
              {"queued_ms", 55.0},
              {"xruns", 0},
              {"resyncs", 1},
              {"reconnects", 0},
              {"latency_ms", 180.0},
              {"latency_source", "cached"},
              {"rate", 48000},
              {"gain", gain},
              {"muted", false},
              {"solo", false},
              {"inverted", false},
              {"balance", 0.0},
              {"route", "stereo"},
              {"matrix", {{"ll", 1.0}, {"lr", 0.0}, {"rl", 0.0}, {"rr", 1.0}}},
              {"meter", {{"peak_db", {-6.0, -9.0}}, {"rms_db", {-14.0, -17.0}}, {"limiter_db", 0.0}}},
              {"spectrum_db", Json::array({-20.0, -30.0, -40.0, -80.0})}};
}
Json frame(Json devices, double volume = 1.0) {
  return Json{{"engine",
               {{"source", "capture:HuygenSync"},
                {"source_active", true},
                {"latency_mode", "balanced"},
                {"group_latency_ms", 90.0},
                {"ring_fill_ms", 40.0},
                {"ingest_trim_ppm", -3.2},
                {"volume", volume}}},
              {"group", {{"kind", "earphones"}, {"sync", {{"verdict", "in_sync"}, {"skew_ms", 0.52}}}}},
              {"spectrum_hz", Json::array({50.0, 200.0, 1000.0, 10000.0})},
              {"devices", std::move(devices)}};
}
UiModel two_outputs() {
  UiModel m;
  m.update(frame(Json::array({device("bt:A", "Rockerz"), device("bt:B", "Buds")})), 0);
  return m;
}
const ctl::TuneRequest* find(const std::vector<ctl::TuneRequest>& rs, const char* method) {
  for (const auto& r : rs) {
    if (r.method == method) return &r;
  }
  return nullptr;
}

// What a terminal of `cols` x `rows` would show, one string per row, and where the pointer can act.
struct Drawn {
  std::vector<std::string> rows;
  ctl::UiHits hits;
  [[nodiscard]] bool has(std::string_view text) const {
    for (const auto& r : rows) {
      if (r.find(text) != std::string::npos) return true;
    }
    return false;
  }
};
// A cell nothing was drawn in holds no character; a terminal shows a space there.
std::string shown(const ftxui::Pixel& pixel) { return pixel.character.empty() ? " " : pixel.character; }
void draw(const UiModel& m, int cols, int rows, Drawn& out) {
  auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(cols), ftxui::Dimension::Fixed(rows));
  ftxui::Render(screen, ctl::render_ui(m, ctl::Palette(false), out.hits));
  out.rows.clear();
  for (int y = 0; y < rows; ++y) {
    std::string row;
    for (int x = 0; x < cols; ++x) row += shown(screen.PixelAt(x, y));
    out.rows.push_back(std::move(row));
  }
}
ftxui::Mouse at(const ftxui::Box& box, ftxui::Mouse::Button button) {
  ftxui::Mouse mouse;
  mouse.button = button;
  mouse.motion = ftxui::Mouse::Pressed;
  mouse.x = box.x_min;
  mouse.y = box.y_min;
  return mouse;
}

}  // namespace

TEST_CASE("ui_01_telemetry_fills_the_model_and_a_malformed_frame_is_survived", "[apps][ui]") {
  UiModel m = two_outputs();
  REQUIRE(m.outputs().size() == 2);
  const auto& o = m.outputs()[0];
  REQUIRE(o.id == "bt:A");
  REQUIRE(o.name == "Rockerz");
  REQUIRE(o.gain == Approx(1.0));
  REQUIRE(o.matrix == std::array<double, 4>{1.0, 0.0, 0.0, 1.0});
  REQUIRE(o.peak_db[0] == Approx(-6.0));
  REQUIRE(o.rms_db[1] == Approx(-17.0));
  REQUIRE(o.spectrum_db.size() == 4);
  REQUIRE(m.spectrum_hz().size() == 4);
  REQUIRE(m.master_gain() == Approx(1.0));

  // Wrong types everywhere: nothing throws, and what cannot be read keeps its default.
  m.update(Json{{"engine", 7},
                {"group", "x"},
                {"spectrum_hz", "y"},
                {"devices", Json::array({1, "two", Json{{"id", 5}},
                                         Json{{"id", "bt:C"},
                                              {"gain", "loud"},
                                              {"meter", 3},
                                              {"matrix", {1, 2}},
                                              {"spectrum_db", {{"a", 1}}}}})}},
           100);
  REQUIRE(m.outputs().size() == 1);
  REQUIRE(m.outputs()[0].id == "bt:C");
  REQUIRE(m.outputs()[0].gain == Approx(1.0));
  REQUIRE(m.outputs()[0].peak_db[0] == Approx(-120.0));
  m.update(Json::array(), 200);
  m.update(Json("text"), 300);
  REQUIRE(m.outputs().size() == 1);
}

TEST_CASE("ui_02_keys_switch_screens_and_quit_and_junk_is_dropped", "[apps][ui]") {
  UiModel m = two_outputs();
  REQUIRE(m.screen() == UiScreen::kDashboard);
  m.on_input("\t");
  REQUIRE(m.screen() == UiScreen::kMixer);
  m.on_input("\t");
  REQUIRE(m.screen() == UiScreen::kTune);
  m.on_input("\t");
  REQUIRE(m.screen() == UiScreen::kDashboard);
  m.on_input("\x1b[Z");  // Shift-Tab
  REQUIRE(m.screen() == UiScreen::kTune);
  m.on_input("\x1bOQ");  // F2
  REQUIRE(m.screen() == UiScreen::kMixer);
  m.on_input("\x1b[11~");  // F1 as other terminals send it
  REQUIRE(m.screen() == UiScreen::kDashboard);
  m.on_input("\x1b[13~");
  REQUIRE(m.screen() == UiScreen::kTune);

  m.on_input("\x1b[5~\x1b[12;40R\x1b[1;zZ\x1b");  // PgUp, a cursor report, half a sequence, a lone ESC
  m.on_input(std::string_view("\0", 1));
  REQUIRE(m.screen() == UiScreen::kTune);
  REQUIRE_FALSE(m.quit());
  REQUIRE(m.take_requests(1000).empty());

  for (const std::string_view key :
       {std::string_view("q"), std::string_view("\x03", 1), std::string_view("\x04", 1)}) {
    UiModel each = two_outputs();
    each.on_input(key);
    REQUIRE(each.quit());
  }
}

TEST_CASE("ui_03_volume_moves_in_decibels_within_the_limits_of_the_api", "[apps][ui]") {
  REQUIRE(UiModel::gain_to_db(1.0) == Approx(0.0).margin(1e-9));
  REQUIRE(UiModel::gain_to_db(0.0) == Approx(UiModel::kSilentDb));
  REQUIRE(UiModel::step_gain(1.0, -6) == Approx(0.5012).epsilon(1e-3));
  REQUIRE(UiModel::step_gain(1.0, 100) == Approx(UiModel::kMaxGain));
  REQUIRE(UiModel::step_gain(1.0, -100) == 0.0);
  REQUIRE(UiModel::step_gain(0.0, 1) == Approx(std::pow(10.0, -59.0 / 20.0)));

  UiModel m = two_outputs();
  m.on_input("\x1bOQ");              // Mixer
  m.on_input("\x1b[D\x1b[D\x1b[D");  // three steps down
  auto sent = m.take_requests(1000);
  REQUIRE(sent.size() == 1);
  REQUIRE(sent[0].method == "output.set_gain");
  REQUIRE(sent[0].params["id"] == "bt:A");
  REQUIRE(sent[0].params["gain"].get<double>() == Approx(std::pow(10.0, -3.0 / 20.0)));
  m.on_input("\x1b[1;2C");  // Shift-right: five steps up
  m.on_input("L");
  m.on_input("+");
  REQUIRE(UiModel::gain_to_db(m.outputs()[0].gain) == Approx(8.0));
  for (int i = 0; i < 10; ++i) m.on_input("L");
  REQUIRE(m.outputs()[0].gain == Approx(UiModel::kMaxGain));
  m.on_input("0");
  REQUIRE(m.outputs()[0].gain == Approx(1.0));
}

TEST_CASE("ui_04_a_held_key_sends_at_most_every_60_ms_and_the_last_value_always_goes_out", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  int sent = 0;
  double last = 1.0;
  for (std::int64_t t = 1000; t < 1300; t += 10) {  // a key repeating every 10 ms for 300 ms
    m.on_input("h");
    for (const auto& r : m.take_requests(t)) {
      REQUIRE(r.method == "output.set_gain");
      last = r.params["gain"].get<double>();
      ++sent;
    }
  }
  REQUIRE(sent >= 4);
  REQUIRE(sent <= 6);
  for (const auto& r : m.take_requests(1400)) {  // the key was let go
    last = r.params["gain"].get<double>();
    ++sent;
  }
  REQUIRE(last == Approx(m.outputs()[0].gain));
  REQUIRE(UiModel::gain_to_db(last) == Approx(-30.0));
  REQUIRE(m.take_requests(2000).empty());
}

TEST_CASE("ui_05_a_value_set_here_is_not_overwritten_by_older_telemetry", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  m.on_input("hh");
  const double set = m.outputs()[0].gain;
  m.update(frame(Json::array({device("bt:A", "Rockerz", 1.0), device("bt:B", "Buds")})), 1010);
  REQUIRE(m.outputs()[0].gain == Approx(set));  // not sent yet
  const auto sent = m.take_requests(1020);
  REQUIRE(sent.size() == 1);
  m.on_reply(sent[0], "", 1025);
  m.update(frame(Json::array({device("bt:A", "Rockerz", 1.0), device("bt:B", "Buds")})), 1100);
  REQUIRE(m.outputs()[0].gain == Approx(set));  // the daemon's frame may predate the change
  m.update(frame(Json::array({device("bt:A", "Rockerz", set), device("bt:B", "Buds")})), 1500);
  REQUIRE(m.outputs()[0].gain == Approx(set));
  m.update(frame(Json::array({device("bt:A", "Rockerz", 0.25), device("bt:B", "Buds")})), 1600);
  REQUIRE(m.outputs()[0].gain == Approx(0.25));        // someone else changed it later
  REQUIRE(m.outputs()[0].peak_db[0] == Approx(-6.0));  // measurements always follow
}

TEST_CASE("ui_06_a_refused_change_shows_why_and_the_daemons_value_comes_back", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  m.on_input("l");
  const auto sent = m.take_requests(1000);
  REQUIRE(sent.size() == 1);
  m.on_reply(sent[0], "no such output in the group", 1010);
  REQUIRE(m.message() == "no such output in the group");
  m.update(frame(Json::array({device("bt:A", "Rockerz", 1.0), device("bt:B", "Buds")})), 1020);
  REQUIRE(m.outputs()[0].gain == Approx(1.0));
  m.on_input("l");  // the next change clears the message
  REQUIRE(m.message().empty());
}

TEST_CASE("ui_07_balance_and_each_cell_of_the_matrix_are_set_and_reset", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  m.on_input("b");
  REQUIRE(m.control() == MixControl::kBalance);
  m.on_input("lll");
  auto sent = m.take_requests(1000);
  REQUIRE(sent.size() == 1);
  REQUIRE(sent[0].method == "output.set_balance");
  REQUIRE(sent[0].params["balance"].get<double>() == Approx(0.15));
  for (int i = 0; i < 10; ++i) m.on_input("H");
  REQUIRE(m.outputs()[0].balance == Approx(-1.0));
  m.on_input("0");
  REQUIRE(m.outputs()[0].balance == Approx(0.0));
  (void)m.take_requests(2000);

  m.on_input("x");
  REQUIRE(m.control() == MixControl::kLL);
  m.on_input("x");
  REQUIRE(m.control() == MixControl::kLR);
  m.on_input("LL");  // 0.5 of the source's right into this output's left
  sent = m.take_requests(3000);
  REQUIRE(sent.size() == 1);
  REQUIRE(sent[0].method == "output.set_matrix");
  REQUIRE(sent[0].params["ll"].get<double>() == Approx(1.0));
  REQUIRE(sent[0].params["lr"].get<double>() == Approx(0.5));
  REQUIRE(sent[0].params["rl"].get<double>() == Approx(0.0));
  REQUIRE(sent[0].params["rr"].get<double>() == Approx(1.0));
  REQUIRE(m.outputs()[0].route == "custom");
  for (int i = 0; i < 10; ++i) m.on_input("L");
  REQUIRE(m.outputs()[0].matrix[1] == Approx(1.0));  // the API's limit
  for (int i = 0; i < 10; ++i) m.on_input("H");
  REQUIRE(m.outputs()[0].matrix[1] == Approx(-1.0));
  m.on_input("0");
  REQUIRE(m.outputs()[0].matrix[1] == Approx(0.0));
  m.on_input("x");
  m.on_input("x");
  REQUIRE(m.control() == MixControl::kRR);
  m.on_input("x");
  REQUIRE(m.control() == MixControl::kLL);  // around again
  m.on_input("v");
  REQUIRE(m.control() == MixControl::kVolume);
}

TEST_CASE("ui_08_route_presets_replace_a_matrix_that_was_still_waiting", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  m.on_input("x");
  m.on_input("h");  // a matrix change, not sent yet
  m.on_input("r");
  auto sent = m.take_requests(1000);
  REQUIRE(sent.size() == 1);
  REQUIRE(sent[0].method == "output.set_route");
  REQUIRE(sent[0].params["route"] == "stereo");  // from "custom" the first preset
  std::vector<std::string> seen;
  for (int i = 0; i < 4; ++i) {
    m.on_input("r");
    sent = m.take_requests(2000 + i * 100);
    REQUIRE(sent.size() == 1);
    seen.push_back(sent[0].params["route"].get<std::string>());
  }
  REQUIRE(seen == std::vector<std::string>{"mono", "left", "right", "stereo"});
  REQUIRE(m.outputs()[0].matrix == std::array<double, 4>{1.0, 0.0, 0.0, 1.0});
}

TEST_CASE("ui_09_mute_solo_and_polarity_go_out_at_once_and_only_our_solo_is_undone", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("m");
  m.on_input("j");  // second output
  m.on_input("s");
  m.on_input("i");
  const auto sent = m.take_requests(1000);
  REQUIRE(sent.size() == 3);
  REQUIRE(find(sent, "output.mute")->params == Json{{"id", "bt:A"}, {"muted", true}});
  REQUIRE(find(sent, "output.solo")->params == Json{{"id", "bt:B"}, {"solo", true}});
  REQUIRE(find(sent, "output.set_polarity")->params == Json{{"id", "bt:B"}, {"inverted", true}});
  REQUIRE(m.outputs()[0].muted);
  REQUIRE(m.outputs()[1].solo);

  // A solo is an aid of this screen: it ends with it. Mute and polarity are settings and stay.
  auto closing = m.closing_requests();
  REQUIRE(find(closing, "output.solo") != nullptr);
  REQUIRE(find(closing, "output.solo")->params == Json{{"id", "bt:B"}, {"solo", false}});
  REQUIRE(find(closing, "output.mute") == nullptr);
  REQUIRE(find(closing, "output.set_polarity") == nullptr);

  // A solo someone else set is not ours to end.
  UiModel other;
  Json d = device("bt:A", "Rockerz");
  d["solo"] = true;
  other.update(frame(Json::array({d})), 0);
  REQUIRE(other.outputs()[0].solo);
  REQUIRE(find(other.closing_requests(), "output.solo") == nullptr);
}

TEST_CASE("ui_10_the_groups_volume_is_set_from_every_screen", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("[[[");
  auto sent = m.take_requests(1000);
  REQUIRE(sent.size() == 1);
  REQUIRE(sent[0].method == "group.set_volume");
  REQUIRE(sent[0].params["gain"].get<double>() == Approx(std::pow(10.0, -3.0 / 20.0)));
  m.on_input("\x1b[13~");  // Tune
  m.on_input("}");
  REQUIRE(UiModel::gain_to_db(m.master_gain()) == Approx(2.0));
  m.on_input("\x1bOP");  // Dashboard: left and right are the group's volume
  m.on_input("\x1b[C");
  REQUIRE(UiModel::gain_to_db(m.master_gain()) == Approx(3.0));
  sent = m.take_requests(2000);
  REQUIRE(sent.size() == 1);
  m.on_reply(sent[0], "", 2010);
  m.update(frame(Json::array({device("bt:A", "Rockerz")}), 1.0), 2100);  // older than our change
  REQUIRE(UiModel::gain_to_db(m.master_gain()) == Approx(3.0));
  m.update(frame(Json::array({device("bt:A", "Rockerz")}), 0.5), 3000);
  REQUIRE(m.master_gain() == Approx(0.5));
}

TEST_CASE("ui_11_the_tune_screen_gets_its_keys_and_shares_the_selection", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("j");
  REQUIRE(m.selected() == 1);
  m.on_input("\x1b[13~");
  REQUIRE(m.tune().selected() == 1);
  m.on_input("\x1b[C");  // lag up by the step
  REQUIRE(m.tune().outputs()[1].shown_ms() == Approx(180.0 + m.tune().step_ms()));
  REQUIRE(m.outputs()[1].gain == Approx(1.0));  // not the mixer's volume
  const auto sent = m.take_requests(1000);
  REQUIRE(find(sent, "output.set_latency") != nullptr);
  REQUIRE(find(sent, "output.set_latency")->params["id"] == "bt:B");
  m.on_input("k");
  REQUIRE(m.tune().selected() == 0);
  m.on_input("\x1bOP");
  REQUIRE(m.selected() == 0);
  m.on_input("q");
  REQUIRE(m.quit());
}

TEST_CASE("ui_12_the_peak_hold_falls_slowly_and_the_selection_follows_its_output", "[apps][ui]") {
  UiModel m = two_outputs();
  Json quiet = device("bt:A", "Rockerz");
  quiet["meter"]["peak_db"] = Json::array({-40.0, -40.0});
  m.update(frame(Json::array({quiet, device("bt:B", "Buds")})), 500);  // half a second later
  REQUIRE(m.outputs()[0].peak_db[0] == Approx(-40.0));
  REQUIRE(m.outputs()[0].peak_hold_db[0] == Approx(-12.0));  // -6 dB, falling 12 dB a second
  m.update(frame(Json::array({quiet, device("bt:B", "Buds")})), 60'000);
  REQUIRE(m.outputs()[0].peak_hold_db[0] == Approx(-40.0));

  m.on_input("j");
  REQUIRE(m.outputs()[m.selected()].id == "bt:B");
  m.update(frame(Json::array({device("bt:B", "Buds"), device("bt:C", "Jack")})), 61'000);  // bt:A left
  REQUIRE(m.outputs()[m.selected()].id == "bt:B");
  m.update(frame(Json::array({device("bt:C", "Jack")})), 62'000);
  REQUIRE(m.selected() == 0);
  m.update(frame(Json::array()), 63'000);
  m.on_input("\x1bOQ");
  m.on_input("mslr0ibx\x1b[C");  // nothing to act on: nothing happens
  REQUIRE(m.take_requests(64'000).empty());
}

TEST_CASE("ui_13_the_dashboard_shows_the_group_and_every_output", "[apps][ui][view]") {
  const UiModel m = two_outputs();
  Drawn d;
  draw(m, 110, 30, d);
  REQUIRE(d.has("HuygenSync"));
  REQUIRE(d.has(" Dashboard  Mixer  Tune "));
  REQUIRE(d.has("capture:HuygenSync"));
  REQUIRE(d.has("playing"));
  REQUIRE(d.has("balanced"));
  REQUIRE(d.has("90 ms"));
  REQUIRE(d.has("in sync"));
  REQUIRE(d.has("0.52 ms apart"));
  REQUIRE(d.has("-3.2 ppm"));
  REQUIRE(d.has("Rockerz"));
  REQUIRE(d.has("Buds"));
  REQUIRE(d.has("locked"));
  REQUIRE(d.has("+0.40"));
  REQUIRE(d.has("Spectrum · Rockerz"));
  REQUIRE(d.has("1k"));
  REQUIRE(d.has("quit"));
}

TEST_CASE("ui_14_the_mixer_shows_every_control_of_the_selected_output", "[apps][ui][view]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  m.on_input("j");
  m.on_input("m");
  m.on_input("b");
  m.on_input("LL");
  Drawn d;
  draw(m, 110, 30, d);
  REQUIRE(d.has("▸ balance"));
  REQUIRE(d.has("R 0.50"));
  REQUIRE(d.has("volume"));
  REQUIRE(d.has("+0.0 dB"));
  REQUIRE(d.has("matrix"));
  REQUIRE(d.has("from L"));
  REQUIRE(d.has("to right"));
  REQUIRE(d.has("1.00"));
  REQUIRE(d.has("route stereo"));
  REQUIRE(d.has("polarity normal"));
  REQUIRE(d.has("MUTED"));
  REQUIRE(d.has("  -6.0 dB"));
  REQUIRE(d.has("rms L -14.0 dB  R -17.0 dB  lim 0.0 dB"));
  REQUIRE(d.has("balance"));

  m.on_input("v");
  for (int i = 0; i < 100; ++i) m.on_input("h");
  draw(m, 110, 30, d);
  REQUIRE(d.has("▸ volume"));
  REQUIRE(d.has("silent"));
}

TEST_CASE("ui_15_the_tune_screen_shows_each_lag", "[apps][ui][view]") {
  UiModel m = two_outputs();
  m.on_input("\x1b[13~");
  m.on_input("\x1b[C");
  Drawn d;
  draw(m, 110, 30, d);
  REQUIRE(d.has("205 ms"));
  REQUIRE(d.has("180 ms"));
  REQUIRE(d.has("sending…"));
  REQUIRE(d.has("saved"));
  REQUIRE(d.has("[25]"));
  REQUIRE(d.has("held back 25 ms"));
  REQUIRE(d.has("undo"));
}

TEST_CASE("ui_16_the_pointer_selects_what_it_clicks_and_the_wheel_adjusts_it", "[apps][ui][view]") {
  UiModel m = two_outputs();
  Drawn d;
  draw(m, 110, 30, d);
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.outputs[1], ftxui::Mouse::Left)));
  REQUIRE(m.selected() == 1);
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.master, ftxui::Mouse::WheelDown)));
  REQUIRE(UiModel::gain_to_db(m.master_gain()) == Approx(-1.0));
  REQUIRE_FALSE(ctl::on_mouse(m, d.hits, at(d.hits.controls[0], ftxui::Mouse::Left)));  // not on this screen
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.tabs[1], ftxui::Mouse::Left)));
  REQUIRE(m.screen() == UiScreen::kMixer);

  draw(m, 110, 30, d);
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.outputs[0], ftxui::Mouse::Left)));
  REQUIRE(m.selected() == 0);
  REQUIRE(ctl::on_mouse(m, d.hits,
                        at(d.hits.controls[static_cast<std::size_t>(MixControl::kRL)], ftxui::Mouse::Left)));
  REQUIRE(m.control() == MixControl::kRL);
  auto wheel = at(d.hits.controls[static_cast<std::size_t>(MixControl::kBalance)], ftxui::Mouse::WheelUp);
  REQUIRE(ctl::on_mouse(m, d.hits, wheel));
  REQUIRE(m.control() == MixControl::kBalance);
  REQUIRE(m.outputs()[0].balance == Approx(0.05));
  wheel.shift = true;
  wheel.button = ftxui::Mouse::WheelDown;
  REQUIRE(ctl::on_mouse(m, d.hits, wheel));
  REQUIRE(m.outputs()[0].balance == Approx(-0.20));
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.outputs[1], ftxui::Mouse::WheelUp)));  // that output's control
  REQUIRE(m.selected() == 1);
  REQUIRE(m.outputs()[1].balance == Approx(0.05));

  ftxui::Mouse nowhere = at(d.hits.tabs[0], ftxui::Mouse::Left);
  nowhere.y = 29;
  nowhere.x = 109;
  REQUIRE_FALSE(ctl::on_mouse(m, d.hits, nowhere));
  ftxui::Mouse released = at(d.hits.tabs[2], ftxui::Mouse::Left);
  released.motion = ftxui::Mouse::Released;
  REQUIRE_FALSE(ctl::on_mouse(m, d.hits, released));
  REQUIRE(m.screen() == UiScreen::kMixer);
}

TEST_CASE("ui_17_any_terminal_size_and_any_device_name_can_be_drawn", "[apps][ui][view]") {
  UiModel m;
  Json odd = device("bt:\x1b[31mX", "Evil\x1b[2J\tname that goes on and on and on and on and on and on");
  m.update(frame(Json::array({odd, device("bt:B", "Büds ♪")})), 0);
  Drawn d;
  for (const auto screen : {"\x1bOP", "\x1bOQ", "\x1b[13~"}) {
    m.on_input(screen);
    for (const auto& [cols, rows] :
         {std::pair{1, 1}, std::pair{20, 5}, std::pair{80, 24}, std::pair{200, 60}}) {
      draw(m, cols, rows, d);
      for (const auto& row : d.rows) REQUIRE(row.find('\x1b') == std::string::npos);
    }
    draw(m, 80, 24, d);
    REQUIRE(d.has("quit"));                      // the keys stay on the screen when the rest does not fit
    REQUIRE(d.has(" Dashboard  Mixer  Tune "));  // 80 columns are enough for whole words
    REQUIRE(d.has("Büds ♪"));
    REQUIRE(d.has("Evil?[2J?name"));
  }
  UiModel none;
  none.update(frame(Json::array()), 0);
  draw(none, 80, 24, d);
  REQUIRE(d.has("no outputs in the group"));
}

TEST_CASE("ui_18_the_drawn_pieces_show_their_numbers", "[apps][ui][view]") {
  REQUIRE(ctl::db_text(-12.34) == "-12.3 dB");
  REQUIRE(ctl::db_text(-60.0) == "-inf dB");
  REQUIRE(ctl::db_text(-120.0) == "-inf dB");
  REQUIRE(ctl::clip("abcdef", 4) == "abc…");
  REQUIRE(ctl::clip("abc", 4) == "abc");
  REQUIRE(ctl::clip("abc", 0).empty());
  REQUIRE(ctl::clean("a\tb\x7f") == "a?b?");
  REQUIRE(ctl::sparkline({0.0, 5.0, -5.0, 2.5}, 6, 5.0) == "  ▁██▅");
  REQUIRE(ctl::sparkline({1.0, 2.0, 5.0}, 2, 5.0) == "▄█");

  const ctl::Palette p(false);
  const auto row = [](ftxui::Element e, int width) {
    auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(width), ftxui::Dimension::Fixed(1));
    ftxui::Render(screen, e);
    std::string out;
    for (int x = 0; x < width; ++x) out += shown(screen.PixelAt(x, 0));
    return out;
  };
  REQUIRE(row(ctl::meter_bar(-30.0, -120.0, 10, p), 10) == "█████─────");  // half of 60 dB
  REQUIRE(row(ctl::meter_bar(-120.0, -120.0, 6, p), 6) == "──────");
  REQUIRE(row(ctl::meter_bar(0.0, 0.0, 6, p), 6) == "██████");
  REQUIRE(row(ctl::meter_bar(-45.0, -15.0, 8, p), 8) == "██────│─");  // the hold mark stays behind
  REQUIRE(row(ctl::slider(0.0, 5, p.accent, p), 5) == "●────");
  REQUIRE(row(ctl::slider(1.0, 5, p.accent, p), 5) == "━━━━●");
  REQUIRE(row(ctl::slider(7.0, 5, p.accent, p), 5) == "━━━━●");  // out of range stays on the track
  REQUIRE(row(ctl::centre_slider(0.0, 7, p.accent, p), 7) == "───●───");
  REQUIRE(row(ctl::centre_slider(1.0, 7, p.accent, p), 7) == "───┼━━●");
  REQUIRE(row(ctl::centre_slider(-1.0, 7, p.accent, p), 7) == "●━━┼───");
}
