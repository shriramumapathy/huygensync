// 'huysyncctl ui': the model (telemetry and keys in, requests out) and the view rendered into a screen of a
// fixed size. No terminal and no daemon; tests/integration/ui_pty_test.cpp has those.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>

#include <ftxui/screen/screen.hpp>

#include "ui_layout_map.hpp"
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
               {{"source", "loopback:Main zone"},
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
  // The whole frame, for a failing check to show (INFO).
  [[nodiscard]] std::string frame() const {
    std::string out;
    for (const auto& r : rows) out += r + "\n";
    return out;
  }
};
// A cell nothing was drawn in holds no character; a terminal shows a space there.
std::string shown(const ftxui::Pixel& pixel) { return pixel.character.empty() ? " " : pixel.character; }
void draw(const UiModel& m, int cols, int rows, Drawn& out) {
  auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(cols), ftxui::Dimension::Fixed(rows));
  out.hits.width = cols;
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
  // The seven tabs, in order, with Tab and Shift-Tab, the digits and F1 to F7.
  REQUIRE(m.screen() == UiScreen::kHome);
  for (const auto next : {UiScreen::kSpeakers, UiScreen::kSound, UiScreen::kWatch, UiScreen::kRoom,
                          UiScreen::kTune, UiScreen::kSettings, UiScreen::kHome}) {
    m.on_input("\t");
    REQUIRE(m.screen() == next);
  }
  m.on_input("\x1b[Z");  // Shift-Tab
  REQUIRE(m.screen() == UiScreen::kSettings);
  m.on_input("\x1b[Z");
  REQUIRE(m.screen() == UiScreen::kTune);
  m.on_input("2");
  REQUIRE(m.screen() == UiScreen::kSpeakers);
  m.on_input("7");
  REQUIRE(m.screen() == UiScreen::kSettings);
  m.on_input("4");
  REQUIRE(m.screen() == UiScreen::kWatch);
  m.on_input("3");
  REQUIRE(m.screen() == UiScreen::kSound);
  m.on_input("\x1bOS");  // F4
  REQUIRE(m.screen() == UiScreen::kWatch);
  m.on_input("\x1b[14~");  // F4 as other terminals send it
  REQUIRE(m.screen() == UiScreen::kWatch);
  m.on_input("\x1b[15~");  // F5
  REQUIRE(m.screen() == UiScreen::kRoom);
  m.on_input("\x1b[17~");  // F6
  REQUIRE(m.screen() == UiScreen::kTune);
  m.on_input("\x1b[18~");  // F7
  REQUIRE(m.screen() == UiScreen::kSettings);
  m.on_input("\x1bOQ");  // F2
  REQUIRE(m.screen() == UiScreen::kSpeakers);
  m.on_input("\x1b[11~");  // F1 as other terminals send it
  REQUIRE(m.screen() == UiScreen::kHome);
  // The selected speaker's details: Enter on Now, Esc back; Tab from them goes on from Now.
  m.on_input("\r");
  REQUIRE(m.screen() == UiScreen::kMixer);
  m.on_input("\x1b");
  REQUIRE(m.screen() == UiScreen::kHome);
  m.on_input("\n");  // Enter as FTXUI passes it on
  REQUIRE(m.screen() == UiScreen::kMixer);
  m.on_input("\t");
  REQUIRE(m.screen() == UiScreen::kSpeakers);
  m.on_input("\x1b[15~");
  REQUIRE(m.screen() == UiScreen::kRoom);
  m.on_input("\x1b[17~");
  REQUIRE(m.screen() == UiScreen::kTune);
  // A terminal's answers to queries are not keys: tmux answers FTXUI's cursor-shape query with a q in it,
  // which quit the interface as it opened (found 2026-11-26).
  m.on_input("\x1bP1$r q0 q\x1b\\");
  m.on_input("\x1b]11;rgb:1515/1616/1c1c\x07");
  m.on_input("\x1b_Gi=1;OK\x1b\\");
  REQUIRE_FALSE(m.quit());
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
  m.on_input("\x1bOP\r");            // Mixer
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
  m.on_input("\x1bOP\r");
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
  m.on_input("\x1bOP\r");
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
  m.on_input("\x1bOP\r");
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
  m.on_input("\x1bOP\r");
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
  m.on_input("\x1bOP\r");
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
  m.on_input("\x1b[15~");  // Tune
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
  m.on_input("\x1b[17~");  // F6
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
  m.on_input("\x1bOP\r");
  REQUIRE(m.screen() == UiScreen::kHome);  // no speaker: no details to open
  m.on_input("msr0ibxx");  // nothing to act on: nothing happens (h and l are the zone volume here)
  REQUIRE(m.take_requests(64'000).empty());
}

TEST_CASE("ui_13_home_shows_the_halo_what_plays_and_every_speaker", "[apps][ui][view]") {
  UiModel m = two_outputs();
  Drawn d;
  draw(m, 140, 40, d);
  INFO(d.frame());
  REQUIRE(d.has("┃╲╱┃ HuygenSync"));
  REQUIRE(d.has(" Home   Speakers   Sound   Watch   Room   Tune   Settings "));
  REQUIRE(d.has("Main zone  ·  2 speakers  ·  This computer's sound"));  // the source in words
  REQUIRE(d.has("● in sync"));      // the header's verdict: both are 0.4 ms off, so 0 ms apart
  REQUIRE(d.has("0.00 ms apart"));  // under the halo
  REQUIRE(d.has("✓ In sync"));
  REQUIRE(d.has("the last minute"));
  REQUIRE(d.has("sounding"));
  REQUIRE(d.has("2 speakers"));
  REQUIRE(d.has("Rockerz"));
  REQUIRE(d.has("Buds"));
  REQUIRE(d.has("Bluetooth"));                 // the kind, in words
  REQUIRE(d.has("in step"));                   // the state, in words
  REQUIRE(d.has("+0.40 ms from the others"));  // the selected speaker opens
  REQUIRE(d.has("clock +12.5 ppm"));
  REQUIRE(d.has("quit"));
  // Never the plumbing: no ids, no addresses, no stream names, no "together zone" or "cached".
  for (const char* plumbing : {"bluealsa:", "AA:BB", "loopback:", "together zone", "cached", "huygensync"}) {
    INFO(plumbing);
    REQUIRE_FALSE(d.has(plumbing));
  }
  // The selected speaker's details: the mixer, with its spectrum.
  m.on_input("\r");
  draw(m, 124, 40, d);
  REQUIRE(d.has("details of Rockerz"));
  REQUIRE(d.has("matrix"));
  REQUIRE(d.has("1k"));
}

TEST_CASE("ui_14_the_mixer_shows_every_control_of_the_selected_output", "[apps][ui][view]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOP\r");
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
  m.on_input("\x1b[17~");
  m.on_input("\x1b[C");
  Drawn d;
  draw(m, 110, 30, d);
  REQUIRE(d.has("205 ms"));
  REQUIRE(d.has("180 ms"));
  REQUIRE(d.has("sending…"));
  REQUIRE(d.has("saved"));
  REQUIRE(d.has("[25]"));
  REQUIRE(d.has("held back 25 ms"));
  m.on_input("?");  // every key of the screen, undo among them
  draw(m, 110, 30, d);
  REQUIRE(d.has("undo"));
  m.on_input("?");
  REQUIRE_FALSE(m.keys_open());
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
  REQUIRE(m.screen() == UiScreen::kSpeakers);
  draw(m, 110, 30, d);
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.tabs[0], ftxui::Mouse::Left)));
  REQUIRE(m.screen() == UiScreen::kHome);
  m.on_input("\r");  // the selected speaker's details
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
  // Every section and the details; the ones drawn from telemetry name the speakers (Speakers, Room and
  // System list what the daemon answers, which this test does not give them).
  for (const auto& [screen, names] :
       {std::pair{"\x1bOP", true}, std::pair{"\x1bOP\r", true}, std::pair{"\x1bOQ", false},
        std::pair{"\x1bOR", true}, std::pair{"\x1bOS", false}, std::pair{"\x1b[15~", true},
        std::pair{"\x1b[17~", false}}) {
    m.on_input(screen);
    for (const auto& [cols, rows] :
         {std::pair{1, 1}, std::pair{20, 5}, std::pair{80, 24}, std::pair{200, 60}}) {
      draw(m, cols, rows, d);
      for (const auto& row : d.rows) REQUIRE(row.find('\x1b') == std::string::npos);
    }
    draw(m, 80, 24, d);
    REQUIRE(d.has("quit"));  // the keys stay on the screen when the rest does not fit
    REQUIRE(
        d.has(" Home   Speakers   Sound   Watch   Room   Tune   Settings "));  // whole words in 80 columns
    INFO(screen << "\n" << d.frame());
    if (!names) continue;
    REQUIRE(d.has("Büds ♪"));
    REQUIRE(d.has("Evil?[2J?name"));
  }
  UiModel none;
  none.update(frame(Json::array()), 0);
  draw(none, 80, 24, d);
  REQUIRE(d.has("No speakers"));
  REQUIRE(d.has("add speakers"));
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

namespace {

Json band(const char* type, double hz, double gain_db, double q = 1.0) {
  return Json{{"type", type}, {"frequency_hz", hz}, {"q", q}, {"gain_db", gain_db}};
}
// Two outputs as the daemon reports their frequency settings; the first has one band.
Json eq_frame(Json first_bands = Json::array({band("peaking", 1000.0, 3.0)}), bool bypass = false,
              Json group_bands = Json::array()) {
  Json a = device("bt:A", "Rockerz");
  a["eq"] = std::move(first_bands);
  a["eq_bypass"] = bypass;
  a["eq_preset"] = "custom";
  a["role"] = "full";
  a["crossover"] = {{"high_pass_hz", 0.0}, {"low_pass_hz", 0.0}, {"slope_db", 24}};
  Json b = device("bt:B", "Buds");
  b["eq"] = Json::array();
  b["eq_bypass"] = false;
  b["eq_preset"] = "flat";
  b["role"] = "full";
  b["crossover"] = {{"high_pass_hz", 0.0}, {"low_pass_hz", 0.0}, {"slope_db", 24}};
  Json f = frame(Json::array({a, b}));
  f["group"]["eq"] = {{"bands", std::move(group_bands)}, {"bypass", false}, {"preset", "flat"}};
  return f;
}
UiModel on_eq_screen() {
  UiModel m;
  m.update(eq_frame(), 0);
  m.on_input("\x1bOR");
  return m;
}
constexpr const char* kUp = "\x1b[A";
constexpr const char* kDown = "\x1b[B";
constexpr const char* kRight = "\x1b[C";
constexpr const char* kLeft = "\x1b[D";

}  // namespace

TEST_CASE("ui_21_the_eq_screen_reads_bands_crossover_and_role_and_survives_junk", "[apps][ui][eq]") {
  UiModel m = on_eq_screen();
  const auto& eq = m.eq();
  REQUIRE(eq.outputs().size() == 2);
  REQUIRE(eq.outputs()[0].eq.bands.size() == 1);
  REQUIRE(eq.outputs()[0].eq.bands[0].gain_db == Approx(3.0));
  REQUIRE(eq.outputs()[1].eq.preset == "flat");
  REQUIRE(eq.group().bands.empty());

  // Wrong types, values out of range and more bands than exist: nothing of it is trusted.
  Json bands = Json::array({band("peaking", 1e9, 99.0, -5.0), band("nonsense", 100.0, 0.0), 7, "x"});
  for (int i = 0; i < 30; ++i) bands.push_back(band("low_shelf", 100.0, 1.0));
  Json f = eq_frame(bands);
  f["devices"][0]["crossover"] = {{"high_pass_hz", "loud"}, {"low_pass_hz", 5.0}, {"slope_db", 7}};
  f["devices"][1]["crossover"] = 3;
  f["group"]["eq"] = "none";
  m.update(f, 1000);
  const auto& o = m.eq().outputs()[0];
  REQUIRE(o.eq.bands.size() == huysync::dsp::kMaxEqBands);
  REQUIRE(o.eq.bands[0].frequency_hz == Approx(20000.0));
  REQUIRE(o.eq.bands[0].gain_db == Approx(12.0));
  REQUIRE(o.eq.bands[0].q == Approx(0.1));
  REQUIRE(o.crossover.high_pass_hz == 0.0F);
  REQUIRE(o.crossover.low_pass_hz == Approx(20.0));
  REQUIRE(o.crossover.slope_db == 24);
  Drawn d;
  draw(m, 110, 34, d);
  REQUIRE(d.has("low_shelf"));
}

TEST_CASE("ui_22_band_keys_change_the_equaliser_and_a_held_key_is_throttled", "[apps][ui][eq]") {
  UiModel m = on_eq_screen();
  m.on_input(kUp);
  m.on_input(kUp);
  auto rs = m.take_requests(1000);
  const auto* r = find(rs, "output.set_eq");
  REQUIRE(r != nullptr);
  REQUIRE(r->params["id"] == "bt:A");
  REQUIRE(r->params["bands"].size() == 1);
  REQUIRE(r->params["bands"][0]["gain_db"].get<double>() == Approx(4.0));
  REQUIRE(r->params["bands"][0]["type"] == "peaking");

  m.on_input(kDown);
  REQUIRE(m.take_requests(1030).empty());  // 30 ms after the last one: not yet
  m.on_input("\x1b[1;2B");                 // Shift: five steps
  rs = m.take_requests(1060);
  REQUIRE(rs.size() == 1);
  REQUIRE(rs[0].params["bands"][0]["gain_db"].get<double>() == Approx(1.0));
  REQUIRE(m.take_requests(2000).empty());  // sent once

  // The limits of the API are the limits of the keys.
  for (int i = 0; i < 100; ++i) m.on_input(kUp);
  REQUIRE(m.eq().outputs()[0].eq.bands[0].gain_db == Approx(12.0));
  for (int i = 0; i < 200; ++i) m.on_input(kDown);
  REQUIRE(m.eq().outputs()[0].eq.bands[0].gain_db == Approx(-24.0));
  for (int i = 0; i < 100; ++i) m.on_input("<");
  REQUIRE(m.eq().outputs()[0].eq.bands[0].frequency_hz == Approx(20.0));
  for (int i = 0; i < 100; ++i) m.on_input(">");
  REQUIRE(m.eq().outputs()[0].eq.bands[0].frequency_hz == Approx(20000.0));
  for (int i = 0; i < 100; ++i) m.on_input("n");
  REQUIRE(m.eq().outputs()[0].eq.bands[0].q == Approx(20.0));
  for (int i = 0; i < 100; ++i) m.on_input("w");
  REQUIRE(m.eq().outputs()[0].eq.bands[0].q == Approx(0.1));

  m.on_input("0");
  m.on_input("t");
  REQUIRE(m.eq().outputs()[0].eq.bands[0].gain_db == 0.0F);
  REQUIRE(m.eq().outputs()[0].eq.bands[0].type == huysync::dsp::BandType::kLowShelf);
  (void)m.take_requests(3000);

  // Add up to ten, move between them, delete.
  for (int i = 0; i < 12; ++i) m.on_input("a");
  REQUIRE(m.eq().outputs()[0].eq.bands.size() == huysync::dsp::kMaxEqBands);
  REQUIRE(m.message().find("ten bands") != std::string::npos);
  REQUIRE(m.eq().band() == 9);
  m.on_input(kRight);
  REQUIRE(m.eq().band() == 9);
  for (int i = 0; i < 20; ++i) m.on_input(kLeft);
  REQUIRE(m.eq().band() == 0);
  for (int i = 0; i < 20; ++i) m.on_input("d");
  REQUIRE(m.eq().outputs()[0].eq.bands.empty());
  REQUIRE(m.eq().outputs()[0].eq.preset == "flat");
  rs = m.take_requests(4000);
  REQUIRE(find(rs, "output.set_eq")->params["bands"].empty());
  m.on_input(kUp);  // nothing to adjust: nothing sent
  REQUIRE(m.take_requests(5000).empty());
}

TEST_CASE("ui_23_an_eq_changed_here_is_not_overwritten_by_older_telemetry_and_a_refusal_puts_it_back",
          "[apps][ui][eq]") {
  UiModel m = on_eq_screen();
  m.on_input(kUp);
  auto rs = m.take_requests(1000);
  m.update(eq_frame(), 1100);  // the daemon's report from before the change
  REQUIRE(m.eq().outputs()[0].eq.bands[0].gain_db == Approx(3.5));
  m.update(eq_frame(Json::array({band("peaking", 1000.0, 3.5)})), 1500);
  REQUIRE(m.eq().outputs()[0].eq.bands[0].gain_db == Approx(3.5));

  m.on_input(kUp);
  rs = m.take_requests(2000);
  m.on_reply(rs[0], "out of range", 2010);
  REQUIRE(m.message() == "out of range");
  m.update(eq_frame(Json::array({band("peaking", 1000.0, 3.5)})), 2020);
  REQUIRE(m.eq().outputs()[0].eq.bands[0].gain_db == Approx(3.5));
}

TEST_CASE("ui_24_presets_bypass_copy_and_the_groups_equaliser", "[apps][ui][eq]") {
  UiModel m = on_eq_screen();
  m.on_input("j");  // the second output, flat
  REQUIRE(m.selected() == 1);
  m.on_input("p");
  auto rs = m.take_requests(1000);
  const auto* r = find(rs, "output.set_eq_preset");
  REQUIRE(r != nullptr);
  REQUIRE(r->params["id"] == "bt:B");
  REQUIRE(r->params["preset"] == "bass_boost");
  REQUIRE_FALSE(m.eq().outputs()[1].eq.bands.empty());  // drawn before the daemon reports it
  m.on_input("P");
  rs = m.take_requests(1100);
  REQUIRE(find(rs, "output.set_eq_preset")->params["preset"] == "flat");
  m.on_input("P");  // back from the first: the last
  rs = m.take_requests(1200);
  REQUIRE(find(rs, "output.set_eq_preset")->params["preset"] == "small_speaker");

  m.on_input(" ");
  rs = m.take_requests(1300);
  REQUIRE(find(rs, "output.bypass_eq")->params == Json{{"id", "bt:B"}, {"bypass", true}});
  // A comparison started here ends with the screen.
  const auto closing = m.closing_requests();
  REQUIRE(find(closing, "output.bypass_eq")->params == Json{{"id", "bt:B"}, {"bypass", false}});
  m.on_input(" ");
  (void)m.take_requests(1400);
  REQUIRE(find(m.closing_requests(), "output.bypass_eq") == nullptr);

  // Copy the first output's band to the second, then to the group.
  m.on_input("v");
  REQUIRE(m.message().find("nothing copied") != std::string::npos);
  m.on_input("k");
  m.on_input("c");
  m.on_input("j");
  m.on_input("v");
  rs = m.take_requests(1500);
  r = find(rs, "output.set_eq");
  REQUIRE(r != nullptr);
  REQUIRE(r->params["id"] == "bt:B");
  REQUIRE(r->params["bands"][0]["gain_db"].get<double>() == Approx(3.0));

  m.on_input("g");
  REQUIRE(m.eq().target() == ctl::EqTarget::kGroup);
  m.on_input("v");
  rs = m.take_requests(1600);
  REQUIRE(find(rs, "group.set_eq")->params["bands"].size() == 1);
  m.on_input(kUp);
  rs = m.take_requests(1700);
  REQUIRE(find(rs, "group.set_eq")->params["bands"][0]["gain_db"].get<double>() == Approx(3.5));
  REQUIRE(find(rs, "output.set_eq") == nullptr);
  m.on_input("p");  // from a curve of one's own: the first preset
  rs = m.take_requests(1800);
  REQUIRE(find(rs, "group.set_eq")->params == Json{{"preset", "flat"}});
  m.on_input("p");
  rs = m.take_requests(1850);
  REQUIRE(find(rs, "group.set_eq")->params == Json{{"preset", "bass_boost"}});
  m.on_input(" ");
  rs = m.take_requests(1900);
  REQUIRE(find(rs, "group.set_eq")->params == Json{{"bypass", true}});
  REQUIRE(find(m.closing_requests(), "group.set_eq")->params == Json{{"bypass", false}});
}

TEST_CASE("ui_25_crossover_and_role_keys", "[apps][ui][eq]") {
  UiModel m = on_eq_screen();
  m.on_input("h");  // the high-pass comes in at its lowest corner
  m.on_input("h");
  auto rs = m.take_requests(1000);
  const auto* r = find(rs, "output.set_crossover");
  REQUIRE(r != nullptr);
  REQUIRE(r->params["id"] == "bt:A");
  REQUIRE(r->params["high_pass_hz"].get<double>() == Approx(22.0));
  REQUIRE(r->params["low_pass_hz"].get<double>() == 0.0);
  REQUIRE(r->params["slope_db"] == 24);
  m.on_input("H");
  m.on_input("H");
  rs = m.take_requests(1100);
  REQUIRE(find(rs, "output.set_crossover")->params["high_pass_hz"].get<double>() == 0.0);  // off again

  m.on_input("l");
  m.on_input("x");
  rs = m.take_requests(1200);
  r = find(rs, "output.set_crossover");
  REQUIRE(r->params["low_pass_hz"].get<double>() == Approx(20000.0));
  REQUIRE(r->params["slope_db"] == 48);
  for (int i = 0; i < 200; ++i) m.on_input("l");
  REQUIRE(m.eq().outputs()[0].crossover.low_pass_hz == Approx(20.0));
  // The two corners never cross.
  m.on_input("h");
  REQUIRE(m.eq().outputs()[0].crossover.high_pass_hz == 0.0F);
  REQUIRE(m.message().find("stays below") != std::string::npos);
  (void)m.take_requests(1300);

  m.on_input("r");  // from a crossover of one's own: the first role
  rs = m.take_requests(1400);
  REQUIRE(find(rs, "output.set_role")->params == Json{{"id", "bt:A"}, {"role", "full"}});
  REQUIRE(m.eq().outputs()[0].crossover.low_pass_hz == 0.0F);
  for (int i = 0; i < 4; ++i) m.on_input("r");
  rs = m.take_requests(1500);
  REQUIRE(rs.back().params["role"] == "sub");
  REQUIRE(m.eq().outputs()[0].crossover.low_pass_hz == Approx(100.0));  // drawn before the daemon reports it
  REQUIRE(m.eq().outputs()[0].crossover.slope_db == 48);                // the slope is kept
}

TEST_CASE("ui_26_the_drawn_curve_is_the_response_of_what_is_on_the_screen", "[apps][ui][eq][view]") {
  UiModel m = on_eq_screen();
  const std::vector<double> hz{100.0, 1000.0, 10000.0};
  auto db = m.eq().response_db(0, hz);
  REQUIRE(db[1] == Approx(3.0).margin(0.01));  // the peak of the band
  REQUIRE(std::abs(db[0]) < 0.2);
  REQUIRE(m.eq().response_db(1, hz)[1] == Approx(0.0).margin(1e-9));
  m.on_input(" ");  // bypassed: flat
  REQUIRE(m.eq().response_db(0, hz)[1] == Approx(0.0).margin(1e-9));
  m.on_input(" ");
  m.update(eq_frame(Json::array({band("peaking", 1000.0, 3.0)}), false,
                    Json::array({band("peaking", 1000.0, -3.0)})),
           5000);
  REQUIRE(m.eq().response_db(0, hz)[1] == Approx(0.0).margin(0.01));  // the group's band takes it back

  // A flat curve is one row of dots at 0 dB, the fourth of nine rows.
  const ctl::Palette p(false);
  const std::vector<double> flat(40, 0.0);
  auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(20), ftxui::Dimension::Fixed(9));
  ftxui::Render(screen, ctl::response_curve(flat, 12.0, -24.0, 9, -1, p));
  for (int y = 0; y < 9; ++y) {
    for (int x = 0; x < 20; ++x) {
      const std::string c = shown(screen.PixelAt(x, y));
      REQUIRE((c != " " && c != "\u2800") == (y == 3));
    }
  }
  REQUIRE(ctl::hz_text(250.0) == "250 Hz");
  REQUIRE(ctl::hz_text(1250.0) == "1.25 kHz");
  REQUIRE(ctl::hz_text(12500.0) == "12.5 kHz");
}

TEST_CASE("ui_27_the_eq_screen_shows_the_bands_and_the_pointer_selects_and_adjusts_them",
          "[apps][ui][eq][view]") {
  UiModel m = on_eq_screen();
  m.on_input("a");
  Drawn d;
  draw(m, 110, 34, d);
  REQUIRE(d.has("this output"));
  REQUIRE(d.has("the group"));
  REQUIRE(d.has("peaking"));
  REQUIRE(d.has("1.00 kHz"));
  REQUIRE(d.has("+3.0 dB"));
  REQUIRE(d.has("preset custom  A/B playing"));
  REQUIRE(d.has("high-pass off"));
  REQUIRE(d.has("slope 24 dB/oct"));
  REQUIRE(d.has("role full"));
  REQUIRE(d.has("10k Hz"));
  REQUIRE(d.has("+12"));
  REQUIRE(d.hits.bands.size() == 2);
  REQUIRE(m.eq().band() == 1);

  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.bands[0], ftxui::Mouse::Left)));
  REQUIRE(m.eq().band() == 0);
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.bands[1], ftxui::Mouse::WheelUp)));
  REQUIRE(m.eq().band() == 1);
  REQUIRE(m.eq().outputs()[0].eq.bands[1].gain_db == Approx(0.5));
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.outputs[1], ftxui::Mouse::Left)));
  REQUIRE(m.selected() == 1);
  draw(m, 110, 34, d);
  REQUIRE(d.has("no bands"));
  m.on_input(" ");
  draw(m, 110, 34, d);
  REQUIRE(d.has("BYPASSED"));
  REQUIRE(d.has("bypassed"));
}

namespace {

Json device_list() {
  return Json{{"outputs", Json::array({Json{{"id", "bluealsa:AA:BB:CC:DD:EE:01"},
                                            {"name", "Kitchen"},
                                            {"kind", "bluetooth"},
                                            {"in_group", true},
                                            {"known", true},
                                            {"battery", 80},
                                            {"codec", "sbc"},
                                            {"codecs", Json::array({"sbc", "aac", "mp3\x1b[2J", "ldac"})}},
                                       Json{{"id", "alsa:hw:0,3"},
                                            {"name", "HDMI \x1b[2J"},
                                            {"kind", "hdmi"},
                                            {"in_group", false},
                                            {"known", false}}})},
              {"bluetooth", Json::array({Json{{"address", "AA:BB:CC:DD:EE:01"},
                                              {"name", "Kitchen"},
                                              {"paired", true},
                                              {"trusted", true},
                                              {"connected", true},
                                              {"audio_sink", true},
                                              {"battery", 12},
                                              {"rssi", -55}},
                                         Json{{"address", "AA:BB:CC:DD:EE:09"},
                                              {"name", "New speaker"},
                                              {"paired", false},
                                              {"connected", false},
                                              {"battery", 400}}})}};  // out of range: not shown
}

// Runs the requests the model has due and answers device.list with `list`.
std::vector<ctl::TuneRequest> serve(UiModel& m, std::int64_t now_ms, const Json& list) {
  auto reqs = m.take_requests(now_ms);
  for (const auto& r : reqs) {
    m.on_reply(r, "", now_ms);
    if (r.method == "device.list") m.on_result(r, list);
  }
  return reqs;
}

bool asks(const std::vector<ctl::TuneRequest>& reqs, const std::string& method) {
  return std::any_of(reqs.begin(), reqs.end(), [&](const auto& r) { return r.method == method; });
}

}  // namespace

TEST_CASE("ui_devices_the_list_is_asked_for_when_the_screen_opens_and_when_devices_change",
          "[apps][ui][devices]") {
  UiModel m = two_outputs();
  REQUIRE_FALSE(asks(serve(m, 0, device_list()), "device.list"));  // not while another screen is shown
  m.on_input("\x1bOQ");
  REQUIRE(asks(serve(m, 10, device_list()), "device.list"));
  REQUIRE(m.devices().rows().size() == 4);
  REQUIRE_FALSE(asks(serve(m, 500, device_list()), "device.list"));
  REQUIRE(asks(serve(m, 10 + ctl::DevicesModel::kRefreshMs, device_list()), "device.list"));
  m.on_event(Json{{"type", "device_changed"},
                  {"change", "added"},
                  {"id", "alsa:hw:1,0"},
                  {"name", "USB DAC"},
                  {"known", false},
                  {"in_group", false}});
  REQUIRE(m.message() == "USB DAC appeared: press a to add it");
  REQUIRE(asks(serve(m, 3100, device_list()), "device.list"));
  m.on_event(Json{{"type", "job"},
                  {"op", "pair"},
                  {"address", "AA:BB:CC:DD:EE:09"},
                  {"state", "failed"},
                  {"message", "no answer"}});
  REQUIRE(m.message() == "pair AA:BB:CC:DD:EE:09: failed (no answer)");
  REQUIRE(asks(serve(m, 3200, device_list()), "device.list"));
}

TEST_CASE("ui_devices_keys_add_remove_and_drive_bluetooth", "[apps][ui][devices]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  serve(m, 0, device_list());
  const auto& rows = m.devices().rows();
  REQUIRE(rows[0].kind == ctl::DeviceRow::Kind::kOutput);
  REQUIRE(rows[2].kind == ctl::DeviceRow::Kind::kBluetooth);
  REQUIRE(rows[2].battery == 12);
  REQUIRE(rows[2].rssi == -55);
  REQUIRE_FALSE(rows[3].battery.has_value());

  // Row 0 is in the group: a removes nothing, r removes it.
  m.on_input("a");
  REQUIRE(m.take_requests(100).empty());
  m.on_input("r");
  auto reqs = m.take_requests(200);
  REQUIRE(reqs.size() == 1);
  REQUIRE(reqs[0].method == "group.remove");
  REQUIRE(reqs[0].params["id"] == "bluealsa:AA:BB:CC:DD:EE:01");
  // Row 1 is not: Enter adds it.
  m.on_input("j");
  m.on_input("\r");
  reqs = m.take_requests(300);
  REQUIRE(reqs[0].method == "group.add");
  REQUIRE(reqs[0].params["id"] == "alsa:hw:0,3");
  // Bluetooth rows: Enter does the next sensible thing; letters do what they say.
  m.on_input("jj");
  REQUIRE(m.devices().selected() == 3);
  m.on_input("\r");
  reqs = m.take_requests(400);
  REQUIRE(reqs[0].method == "device.pair");
  REQUIRE(reqs[0].params["address"] == "AA:BB:CC:DD:EE:09");
  m.on_input("k");
  m.on_input("\r");
  REQUIRE(m.take_requests(500)[0].method == "device.disconnect");  // connected already
  for (const auto& [key, method] : {std::pair{"c", "device.connect"}, std::pair{"t", "device.trust"},
                                    std::pair{"f", "device.forget"}, std::pair{"d", "device.disconnect"}}) {
    m.on_input(key);
    REQUIRE(m.take_requests(600)[0].method == method);
  }
  m.on_input("j");
  m.on_input("j");  // past the end: stays on the last row
  REQUIRE(m.devices().selected() == 3);
  m.on_input("\x1b[A");
  REQUIRE(m.devices().selected() == 2);
}

TEST_CASE("ui_devices_scan_and_auto_join_toggle_and_put_back_a_refusal", "[apps][ui][devices]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  serve(m, 0, device_list());
  m.on_input("s");
  auto reqs = m.take_requests(100);
  REQUIRE(reqs[0].method == "device.scan");
  REQUIRE(reqs[0].params["on"] == true);
  REQUIRE(m.devices().scanning());
  m.on_reply(reqs[0], "Bluetooth is not available", 100);
  REQUIRE_FALSE(m.devices().scanning());
  REQUIRE(m.message() == "Bluetooth is not available");
  REQUIRE(m.devices().auto_join());
  m.on_input("A");
  reqs = m.take_requests(200);
  REQUIRE(reqs[0].method == "group.configure");
  REQUIRE(reqs[0].params["auto_join"] == false);
  m.on_reply(reqs[0], "", 200);
  REQUIRE_FALSE(m.devices().auto_join());
  REQUIRE(m.message().starts_with("auto-join off"));
  // Telemetry has the last word.
  Json f = frame(Json::array({device("bt:A", "Rockerz")}));
  f["group"]["auto_join"] = true;
  m.update(f, 300);
  REQUIRE(m.devices().auto_join());
}

TEST_CASE("ui_dashboard_D_and_M_switch_dialogue_and_mono", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_input("D");
  auto reqs = m.take_requests(100);
  REQUIRE(reqs.back().method == "group.set_voice");
  REQUIRE(reqs.back().params["dialogue"] == true);
  REQUIRE(m.sound().dialogue());
  m.on_input("M");
  reqs = m.take_requests(200);
  REQUIRE(reqs.back().params["mono"] == true);
  Drawn d;
  draw(m, 160, 40, d);
  REQUIRE(d.has("dialogue"));
}

TEST_CASE("ui_dashboard_keys_follow_the_daemons_shortcut_table", "[apps][ui]") {
  UiModel m = two_outputs();
  const ctl::TuneRequest get{"shortcuts.get", Json::object()};
  m.on_result(get,
              Json{{"actions", Json::array({Json{{"id", "dialogue"}, {"tui", "G"}, {"default_tui", "D"}},
                                            Json{{"id", "mono"}, {"tui", "M"}, {"default_tui", "M"}},
                                            Json{{"id", "night"}, {"tui", "\x1b"}, {"default_tui", "n"}}})}});
  m.on_input("D");  // moved to G: D does nothing now
  REQUIRE(m.take_requests(100).empty());
  m.on_input("G");
  auto reqs = m.take_requests(200);
  REQUIRE(reqs.size() == 1);
  REQUIRE(reqs[0].method == "group.set_voice");
  Drawn d;
  draw(m, 200, 40, d);
  REQUIRE(d.has("G dialogue"));
  REQUIRE(d.has("n night"));  // an unusable key from the daemon is ignored: the default stays
  // Changed elsewhere: asked for again.
  m.on_event(Json{{"type", "shortcuts_changed"}});
  REQUIRE(m.take_requests(300)[0].method == "shortcuts.get");
}

TEST_CASE("ui_battery_events_say_what_the_daemon_says_on_any_screen", "[apps][ui]") {
  UiModel m = two_outputs();
  m.on_event(Json{
      {"type", "battery"}, {"change", "warn"}, {"text", "Kitchen is at 18 %, about 40 minutes left\x1b[2J"}});
  REQUIRE(m.message() == "Kitchen is at 18 %, about 40 minutes left[2J");
}

TEST_CASE("ui_devices_v_switches_to_the_next_codec_the_speaker_offers", "[apps][ui][devices]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  serve(m, 0, device_list());
  const auto& rows = m.devices().rows();
  REQUIRE(rows[0].codec == "sbc");
  REQUIRE(rows[0].codecs ==
          std::vector<std::string>{"sbc", "aac", "ldac"});  // a name we do not know is dropped
  m.on_input("v");
  auto reqs = m.take_requests(100);
  REQUIRE(reqs.size() == 1);
  REQUIRE(reqs[0].method == "device.set_codec");
  REQUIRE(reqs[0].params["id"] == "bluealsa:AA:BB:CC:DD:EE:01");
  REQUIRE(reqs[0].params["codec"] == "aac");
  REQUIRE(m.message().starts_with("switching Kitchen to aac"));
  // The daemon says it is done; the list is asked for again and the message says what comes next.
  m.on_event(Json{
      {"type", "codec_changed"}, {"id", "bluealsa:AA:BB:CC:DD:EE:01"}, {"codec", "aac"}, {"job", "j-3"}});
  REQUIRE(m.message() == "Kitchen now plays aac: measuring it again");
  reqs = m.take_requests(200);
  REQUIRE(reqs.back().method == "device.list");
  // The HDMI output has no codecs: nothing is sent.
  m.on_input("j");
  m.on_input("v");
  REQUIRE(m.take_requests(300).empty());
  REQUIRE(m.message().starts_with("no codec choice"));
  // C switches the codec policy; a refusal puts back what the daemon has.
  REQUIRE_FALSE(m.devices().codecs_auto());
  m.on_input("C");
  reqs = m.take_requests(400);
  REQUIRE(reqs[0].method == "group.configure");
  REQUIRE(reqs[0].params["codec_policy"] == "auto");
  m.on_reply(reqs[0], "", 400);
  REQUIRE(m.devices().codecs_auto());
  REQUIRE(m.message().starts_with("codecs auto"));
  m.on_input("C");
  reqs = m.take_requests(500);
  m.on_reply(reqs[0], "no", 500);
  REQUIRE(m.devices().codecs_auto());
  // S switches self-heal (P23); while a check runs, the top bar says the microphone is listening.
  REQUIRE_FALSE(m.devices().self_heal());
  m.on_input("S");
  reqs = m.take_requests(600);
  REQUIRE(reqs[0].method == "group.configure");
  REQUIRE(reqs[0].params["self_heal"] == true);
  m.on_reply(reqs[0], "", 600);
  REQUIRE(m.message().starts_with("self-heal on"));
  Drawn d;
  draw(m, 120, 30, d);
  REQUIRE_FALSE(d.has("◉ listening"));
  m.on_event(Json{{"type", "self_heal"}, {"id", "bluealsa:AA:BB:CC:DD:EE:01"}, {"listening", true}});
  draw(m, 120, 30, d);
  REQUIRE(d.has("◉ listening"));
  m.on_event(Json{{"type", "self_heal"}, {"id", "bluealsa:AA:BB:CC:DD:EE:01"}, {"listening", false}});
  draw(m, 120, 30, d);
  REQUIRE_FALSE(d.has("◉ listening"));
}

TEST_CASE("ui_devices_screen_draws_rows_battery_and_hostile_names", "[apps][ui][view][devices]") {
  UiModel m = two_outputs();
  m.on_input("\x1bOQ");
  Drawn d;
  draw(m, 120, 30, d);
  REQUIRE(d.has("Asking the daemon"));
  serve(m, 0, device_list());
  for (const auto& [cols, rows] : {std::pair{1, 1}, std::pair{40, 10}, std::pair{200, 60}}) {
    draw(m, cols, rows, d);
    for (const auto& row : d.rows) REQUIRE(row.find('\x1b') == std::string::npos);
  }
  draw(m, 140, 30, d);
  REQUIRE(d.has("Kitchen"));
  INFO(d.frame());
  REQUIRE(d.has("playing here"));
  REQUIRE(d.has("80%"));
  REQUIRE(d.has("12%"));
  REQUIRE(d.has("▂▄▆█"));  // -55 dBm: full signal
  REQUIRE(d.has("SBC +2"));
  REQUIRE(d.has("HDMI ?[2J"));  // a hostile name is drawn, its control characters are not
  REQUIRE(d.has("auto-join    on"));
  REQUIRE(d.has("s find"));
  REQUIRE_FALSE(d.has("dBm"));  // the plumbing stays out
  REQUIRE_FALSE(d.has("AA:BB"));
  REQUIRE(d.hits.devices.size() == 4);
  // A click on a row selects it.
  REQUIRE(ctl::on_mouse(m, d.hits, at(d.hits.devices[3], ftxui::Mouse::Left)));
  REQUIRE(m.devices().selected() == 3);
}

TEST_CASE("ui_sound_s_asks_for_the_scenes_then_applies_the_next_one", "[apps][ui][sound]") {
  UiModel m = two_outputs();
  m.on_input("3");  // Sound
  REQUIRE(m.screen() == UiScreen::kSound);
  m.take_requests(0);
  m.on_input("s");
  auto reqs = m.take_requests(0);
  REQUIRE(reqs.size() == 1);
  REQUIRE(reqs[0].method == "scene.list");
  m.on_reply(reqs[0], "", 0);
  const Json both{{"scenes", Json::array({Json{{"name", "Day"}}, Json{{"name", "Movie"}}})}};
  m.on_result(reqs[0], both);
  reqs = m.take_requests(10);
  REQUIRE(reqs.size() == 1);
  REQUIRE(reqs[0].method == "scene.apply");
  REQUIRE(reqs[0].params["name"] == "Day");  // none in use: the first
  REQUIRE(m.message() == "crossfading to Day…");
  // With Day in use, the next is Movie, and after Movie Day again.
  Json f = frame(Json::array({device("bt:A", "Rockerz"), device("bt:B", "Buds")}));
  f["group"]["scene"] = {{"current", "Day"}, {"crossfading", false}};
  m.update(f, 20);
  m.on_input("s");
  reqs = m.take_requests(30);
  m.on_result(reqs[0], both);
  REQUIRE(m.take_requests(40)[0].params["name"] == "Movie");
  f["group"]["scene"] = {{"current", "Movie"}, {"crossfading", false}};
  m.update(f, 50);
  m.on_input("s");
  reqs = m.take_requests(60);
  m.on_result(reqs[0], both);
  REQUIRE(m.take_requests(70)[0].params["name"] == "Day");
  // None saved, and a refusal: said, nothing applied.
  m.on_input("s");
  reqs = m.take_requests(80);
  m.on_result(reqs[0], Json{{"scenes", Json::array()}});
  REQUIRE(m.take_requests(90).empty());
  REQUIRE(m.message() == "no scenes saved: huysyncctl scene save NAME");
  m.on_input("s");
  reqs = m.take_requests(100);
  m.on_reply(reqs[0], "scenes are not available", 100);
  REQUIRE(m.take_requests(110).empty());
  REQUIRE(m.message() == "scenes are not available");
}

TEST_CASE("ui_sound_night_loudness_and_sleep_toggle_and_show_on_now", "[apps][ui][sound][view]") {
  UiModel m;
  Json f = frame(Json::array({device("bt:A", "Rockerz")}));
  f["group"]["night"] = false;
  f["group"]["scene"] = {{"current", "Movie"}, {"crossfading", true}};
  f["group"]["sleep_remaining_s"] = 0.0;
  f["engine"]["loudness"] = {{"enabled", true}, {"target_lufs", -18.0}};
  f["engine"]["loudness_gain_db"] = 4.5;
  f["engine"]["lipsync_ms"] = 263.0;
  m.update(f, 0);
  REQUIRE(m.sound().loudness());
  REQUIRE(m.sound().scene() == "Movie");
  m.on_input("n");
  auto reqs = m.take_requests(0);
  REQUIRE(reqs[0].method == "group.night_mode");
  REQUIRE(reqs[0].params["on"] == true);
  m.on_reply(reqs[0], "refused", 0);
  REQUIRE_FALSE(m.sound().night());  // put back
  m.on_input("u");
  reqs = m.take_requests(10);
  REQUIRE(reqs[0].method == "source.set_loudness");
  REQUIRE(reqs[0].params["enabled"] == false);
  // The sleep timer goes off -> 15 -> 30 -> 60 -> 90 -> off, from what is left.
  m.on_input("z");
  REQUIRE(m.take_requests(20)[0].params["minutes"] == 15);
  f["group"]["sleep_remaining_s"] = 14.0 * 60.0;
  m.update(f, 30);
  m.on_input("z");
  REQUIRE(m.take_requests(40)[0].params["minutes"] == 30);
  f["group"]["sleep_remaining_s"] = 89.0 * 60.0;
  m.update(f, 50);
  m.on_input("z");
  REQUIRE(m.take_requests(60)[0].params["minutes"] == 0);
  REQUIRE(m.message() == "sleep timer off");

  f["group"]["sleep_remaining_s"] = 25.0 * 60.0 + 10.0;
  m.update(f, 70);
  Drawn d;
  draw(m, 124, 40, d);
  INFO(d.frame());
  REQUIRE(d.has("Movie"));
  REQUIRE(d.has("fading in"));
  REQUIRE(d.has("loudness +4.5 dB"));
  REQUIRE(d.has("26 min"));
  REQUIRE(d.has("hold the picture 263 ms"));
  REQUIRE(d.has("n night"));
  REQUIRE(d.has("Movie scene"));  // and in the header
  // Sound names the scene too, with how to go to the next.
  m.on_input("3");
  draw(m, 124, 40, d);
  REQUIRE(d.has("scene Movie"));
  REQUIRE(d.has("s: next"));
}

TEST_CASE("ui_layout_map_draws_where_the_speakers_stand", "[apps][ui][surround]") {
  const auto m = huysync::ctl::layout_map(
      {"front_left", "front_right", "front_centre", "rear_left", "rear_right", "sub", "nonsense"});
  REQUIRE(m.size() == 3);
  REQUIRE(m[0] == "FL          C     Sub   FR");
  REQUIRE(m[1] == "            you");
  REQUIRE(m[2] == "RL                      RR");
  const auto party = huysync::ctl::layout_map({"centre", "centre", "centre"});
  REQUIRE(party[0] == "            Mx3");
}

TEST_CASE("ui_snapshots_every_section_at_three_sizes", "[apps][ui][view]") {
  // Every section and the details at 80x24, 120x40, 124x40 (the board's) and 200x60. With
  // HUYSYNC_UI_SNAPSHOTS set to a folder, the frames are written there as text, for a person to look at;
  // either way every one draws with the keys and the six sections in view.
  UiModel m = two_outputs();
  const char* dir = std::getenv("HUYSYNC_UI_SNAPSHOTS");
  Drawn d;
  for (const auto& [key, name] :
       {std::pair{"1", "now"}, std::pair{"\n", "details"}, std::pair{"2", "speakers"},
        std::pair{"3", "sound"}, std::pair{"4", "watch"}, std::pair{"5", "room"}, std::pair{"6", "tune"},
        std::pair{"7", "settings"}}) {
    m.on_input(key);
    for (const auto& [cols, rows] :
         {std::pair{80, 24}, std::pair{120, 40}, std::pair{124, 40}, std::pair{200, 60}}) {
      draw(m, cols, rows, d);
      INFO(name << " " << cols << "x" << rows << "\n" << d.frame());
      REQUIRE(d.has("quit"));
      REQUIRE(d.has(" Settings "));
      if (dir != nullptr) {
        std::ofstream(std::string(dir) + "/" + name + "-" + std::to_string(cols) + "x" +
                      std::to_string(rows) + ".txt")
            << d.frame();
      }
    }
  }
}

TEST_CASE("ui_forms_o_lists_a_sections_actions_and_a_form_sends_its_method", "[apps][ui][forms]") {
  UiModel m = two_outputs();
  m.take_requests(0);
  m.on_input("o");  // Now's further actions
  REQUIRE(m.form().listing());
  m.on_input("n");  // rename: the selected speaker filled in
  REQUIRE(m.form().editing());
  REQUIRE(m.form().form()->method == "device.rename");
  REQUIRE(m.form().form()->fields[0].value == "bt:A");
  m.on_input("\t");
  m.on_input("Kitchen ♪");
  m.on_input("\x7f");  // the note goes, whole
  m.on_input("\r");
  auto reqs = m.take_requests(10);
  REQUIRE(reqs.size() == 1);
  REQUIRE(reqs[0].method == "device.rename");
  REQUIRE(reqs[0].params == Json{{"id", "bt:A"}, {"name", "Kitchen "}});
  m.on_reply(reqs[0], "", 10);
  m.on_result(reqs[0], Json{{"id", "bt:A"}, {"name", "Kitchen "}});
  REQUIRE(m.form().result()[0] == "id: bt:A");
  Drawn d;
  draw(m, 124, 40, d);
  REQUIRE(d.has("Rename the speaker"));
  if (const char* dir = std::getenv("HUYSYNC_UI_SNAPSHOTS"))
    std::ofstream(std::string(dir) + "/form-reply-124x40.txt") << d.frame();
  m.on_input("x");  // any key closes the reply, and does nothing else
  REQUIRE_FALSE(m.form().open());
  REQUIRE(m.take_requests(20).empty());
  REQUIRE_FALSE(m.confirming_remove());
}

TEST_CASE("ui_forms_check_what_is_typed_and_send_numbers_choices_and_json", "[apps][ui][forms]") {
  UiModel m = two_outputs();
  m.take_requests(0);
  m.on_input("3");  // Sound
  m.on_input("o");
  m.on_input("l");  // layout: a choice, an optional number, an optional id
  m.on_input("\x1b[C\x1b[C");
  REQUIRE(m.form().form()->fields[0].value == "pair");
  m.on_input("\t");
  m.on_input("eighty");
  m.on_input("\r");
  REQUIRE(m.form().error() == "crossover, Hz: not a number");
  REQUIRE(m.take_requests(10).empty());
  for (int i = 0; i < 6; ++i) m.on_input("\x7f");
  m.on_input("80");
  m.on_input("\r");
  auto reqs = m.take_requests(20);
  REQUIRE(reqs[0].method == "group.set_layout");
  REQUIRE(reqs[0].params == Json{{"layout", "pair"}, {"crossover_hz", 80.0}});
  m.on_reply(reqs[0], "a pair needs two outputs", 20);
  REQUIRE(m.form().result()[0] == "refused: a pair needs two outputs");
  m.on_input(" ");
  // JSON fields are checked; a required field left empty is said.
  m.on_input("o");
  m.on_input("v");  // save a hearing profile
  m.on_input("\r");
  REQUIRE(m.form().error() == "profile name: needed");
  m.on_input("Mum\t[{\"hz\":1000");
  m.on_input("\r");
  REQUIRE(m.form().error().find("not JSON") != std::string::npos);
  m.on_input(",\"level_db\":-40}]\r");
  reqs = m.take_requests(30);
  REQUIRE(reqs[0].method == "hearing.save");
  REQUIRE(reqs[0].params["points"][0]["level_db"] == -40);
  m.on_input("\x1b");
  REQUIRE_FALSE(m.form().open());
}

TEST_CASE("ui_forms_stopping_the_daemon_asks_twice_and_a_list_is_shown_whole", "[apps][ui][forms]") {
  UiModel m = two_outputs();
  m.take_requests(0);
  m.on_input("7");  // Settings
  m.on_input("o");
  m.on_input("Q");
  m.on_input("\r");
  REQUIRE(m.form().confirming());
  for (const auto& r : m.take_requests(10)) REQUIRE(r.method != "engine.shutdown");  // not yet
  m.on_input("\r");
  auto sent = m.take_requests(20);
  REQUIRE(std::any_of(sent.begin(), sent.end(), [](const auto& r) { return r.method == "engine.shutdown"; }));
  m.on_input("\x1b");  // the reply on show: a key closes it and does nothing else
  REQUIRE_FALSE(m.form().open());
  m.on_input("o");
  m.on_input("a");  // receivers: nothing to fill in, sent at once
  auto reqs = m.take_requests(30);
  REQUIRE(reqs.size() == 1);
  REQUIRE(reqs[0].method == "receivers.list");
  m.on_result(reqs[0],
              Json{{"receivers", Json::array({Json{{"kind", "airplay"}}, Json{{"kind", "spotify"}}})}});
  REQUIRE(m.form().result().size() == 3);
  REQUIRE(m.form().result()[0] == "receivers:");
  // Every section has its list, and every action names a method of the API.
  for (const char* section : {"Home", "Speakers", "Sound", "Watch", "Room", "Tune", "Settings"}) {
    const auto actions = ctl::FormModel::catalogue(section);
    REQUIRE_FALSE(actions.empty());
    for (const auto& a : actions) REQUIRE(a.method.find('.') != std::string::npos);
  }
}
