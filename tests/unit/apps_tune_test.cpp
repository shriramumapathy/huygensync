#include <catch2/catch_test_macros.hpp>

#include <sstream>

#include "cli.hpp"
#include "tune.hpp"

using namespace huysync;
using api::Json;
using ctl::Key;

namespace {

Json device(const char* id, const char* name, double latency, bool muted = false) {
  return Json{{"id", id},
              {"name", name},
              {"state", "locked"},
              {"latency_ms", latency},
              {"muted", muted},
              {"queued_ms", 55.0},
              {"sync_error_ms", 0.4},
              {"xruns", 0},
              {"latency_source", latency > 0 ? "cached" : "default"}};
}
Json frame(Json devices) {
  return Json{{"engine", {{"source", "capture:HuygenSync"}, {"group_latency_ms", 90.0}}},
              {"group", {{"kind", "earphones"}, {"sync", {{"verdict", "in_sync"}, {"skew_ms", 0.52}}}}},
              {"devices", std::move(devices)}};
}
ctl::TuneModel two_outputs() {
  ctl::TuneModel m;
  m.update(frame(Json::array({device("bt:A", "Rockerz", 0.0), device("bt:B", "Buds", 0.0)})), 0);
  return m;
}
std::vector<std::string> lines_of(const std::string& text) {
  std::vector<std::string> out;
  std::istringstream in(text);
  for (std::string l; std::getline(in, l);) out.push_back(l);
  return out;
}
std::size_t cells(const std::string& s) {
  std::size_t n = 0;
  for (const char c : s) n += (static_cast<unsigned char>(c) & 0xC0U) != 0x80U ? 1U : 0U;
  return n;
}

}  // namespace

TEST_CASE("tune_01_terminal_bytes_become_keys_and_junk_is_dropped", "[apps][tune]") {
  using K = std::vector<Key>;
  REQUIRE(ctl::decode_keys("\x1b[A\x1b[B\x1b[C\x1b[D") == K{Key::kUp, Key::kDown, Key::kMore, Key::kLess});
  REQUIRE(ctl::decode_keys("\x1bOC") == K{Key::kMore});  // application cursor mode
  REQUIRE(ctl::decode_keys("\x1b[1;2C\x1b[1;2D") == K{Key::kMoreFast, Key::kLessFast});  // Shift held
  REQUIRE(ctl::decode_keys("hjklHL") ==
          K{Key::kLess, Key::kDown, Key::kUp, Key::kMore, Key::kLessFast, Key::kMoreFast});
  REQUIRE(ctl::decode_keys("1234ms0ucq") == K{Key::kStep1, Key::kStep2, Key::kStep3, Key::kStep4, Key::kMute,
                                              Key::kSolo, Key::kZero, Key::kUndo, Key::kClick, Key::kQuit});
  REQUIRE(ctl::decode_keys(std::string_view("\x03", 1)) == K{Key::kQuit});  // Ctrl-C in raw mode
  REQUIRE(ctl::decode_keys("\x1b[5~zZ\x1b").empty());                       // PgUp, unknown, lone ESC
  REQUIRE(ctl::decode_keys("\x1b[1;").empty());                             // cut off mid-sequence
  REQUIRE(ctl::decode_keys("").empty());
  REQUIRE(ctl::parse_command(std::vector<std::string_view>{"tune"})->kind == ctl::Command::Kind::kTune);
  REQUIRE_FALSE(ctl::parse_command(std::vector<std::string_view>{"tune", "x"}).ok());
}

TEST_CASE("tune_02_a_held_key_sends_few_requests_and_always_the_last_value", "[apps][tune]") {
  auto m = two_outputs();
  REQUIRE(m.step_ms() == 25.0);
  std::vector<ctl::TuneRequest> sent;
  std::int64_t now = 1000;
  for (int i = 0; i < 20; ++i, now += 30) {  // 20 presses in 600 ms
    m.on_key(Key::kMore);
    for (auto& r : m.take_requests(now)) sent.push_back(r);
    REQUIRE(m.outputs()[0].shown_ms() == 25.0 * (i + 1));  // the screen follows every press
  }
  for (auto& r : m.take_requests(now + 200)) sent.push_back(r);
  REQUIRE(sent.size() <= 6);
  REQUIRE(sent.back().method == "output.set_latency");
  REQUIRE(sent.back().params == Json{{"id", "bt:A"}, {"latency_ms", 500.0}});
  REQUIRE(m.take_requests(now + 1000).empty());  // nothing is sent twice

  // Bounded at both ends, and whole milliseconds only.
  m.on_key(Key::kStep4);
  for (int i = 0; i < 40; ++i) m.on_key(Key::kMoreFast);
  REQUIRE(m.outputs()[0].shown_ms() == ctl::TuneModel::kMaxLagMs);
  m.on_key(Key::kZero);
  m.on_key(Key::kLess);
  REQUIRE(m.outputs()[0].shown_ms() == 0.0);
  REQUIRE(m.message().find("raise the other") != std::string::npos);
  m.on_key(Key::kStep1);
  m.on_key(Key::kMore);
  REQUIRE(m.outputs()[0].shown_ms() == 1.0);
}

TEST_CASE("tune_03_old_telemetry_never_undoes_a_change_and_a_refusal_is_shown", "[apps][tune]") {
  auto m = two_outputs();
  const auto stale = frame(Json::array({device("bt:A", "Rockerz", 0.0), device("bt:B", "Buds", 0.0)}));
  m.on_key(Key::kMore);
  m.update(stale, 10);  // before it is even sent
  REQUIRE(m.outputs()[0].shown_ms() == 25.0);
  auto sent = m.take_requests(1000);
  REQUIRE(sent.size() == 1);
  m.on_reply(sent[0], "", 1001);
  m.update(stale, 1050);  // a frame the daemon produced before it saw the request
  REQUIRE(m.outputs()[0].shown_ms() == 25.0);
  m.update(frame(Json::array({device("bt:A", "Rockerz", 25.0), device("bt:B", "Buds", 0.0)})), 1500);
  REQUIRE(m.outputs()[0].lag_ms == 25.0);
  REQUIRE_FALSE(m.outputs()[0].target_ms.has_value());

  // Undo goes back to the value the output had when the screen opened.
  m.on_key(Key::kUndo);
  REQUIRE(m.outputs()[0].shown_ms() == 0.0);
  sent = m.take_requests(2000);
  REQUIRE(sent.size() == 1);
  m.on_reply(sent[0], "latency out of range", 2001);
  REQUIRE(m.message() == "latency out of range");
  m.update(frame(Json::array({device("bt:A", "Rockerz", 25.0), device("bt:B", "Buds", 0.0)})), 2002);
  REQUIRE(m.outputs()[0].shown_ms() == 25.0);  // what the daemon really has
}

TEST_CASE("tune_04_mute_and_solo_ask_for_exactly_the_changes_needed", "[apps][tune]") {
  ctl::TuneModel m;
  m.update(frame(Json::array({device("a", "A", 0), device("b", "B", 0), device("c", "C", 0, true)})), 0);
  m.on_key(Key::kDown);
  REQUIRE(m.selected() == 1);
  m.on_key(Key::kSolo);  // b alone: a is muted, c already was
  auto sent = m.take_requests(0);
  REQUIRE(sent.size() == 1);
  REQUIRE(sent[0].method == "output.mute");
  REQUIRE(sent[0].params == Json{{"id", "a"}, {"muted", true}});
  m.on_key(Key::kSolo);  // again: everything comes back
  sent = m.take_requests(1);
  REQUIRE(sent.size() == 2);
  REQUIRE(sent[0].params == Json{{"id", "a"}, {"muted", false}});
  REQUIRE(sent[1].params == Json{{"id", "c"}, {"muted", false}});
  m.on_key(Key::kMute);
  sent = m.take_requests(2);
  REQUIRE(sent.size() == 1);
  REQUIRE(sent[0].params == Json{{"id", "b"}, {"muted", true}});

  // The selection stays on the same output when the list changes, and stays valid when it goes away.
  m.update(frame(Json::array({device("z", "Z", 0), device("b", "B", 0)})), 3000);
  REQUIRE(m.outputs()[m.selected()].id == "b");
  m.update(frame(Json::array({device("z", "Z", 0)})), 3100);
  REQUIRE(m.selected() == 0);
  m.update(frame(Json::array()), 3200);
  for (const Key k : {Key::kMore, Key::kMute, Key::kSolo, Key::kZero, Key::kUndo, Key::kDown, Key::kUp})
    m.on_key(k);  // no output: nothing to act on, nothing breaks
  REQUIRE(m.take_requests(9000).empty());
  m.on_key(Key::kQuit);
  REQUIRE(m.quit());
}

TEST_CASE("tune_05_the_click_key_cycles_test_ticks_and_system_audio", "[apps][tune]") {
  auto m = two_outputs();
  m.on_key(Key::kClick);
  auto sent = m.take_requests(0);
  REQUIRE(sent.size() == 1);
  REQUIRE(sent[0].method == "source.select");
  REQUIRE(sent[0].params == Json{{"kind", "click"}, {"params", {{"period_ms", 2000}}}});
  m.on_key(Key::kClick);
  REQUIRE(m.take_requests(0)[0].params["params"]["period_ms"] == 500);
  m.on_key(Key::kClick);
  REQUIRE(m.take_requests(0)[0].params == Json{{"kind", "loopback"}});
  REQUIRE(m.closing_requests().empty());  // nothing of this screen is left behind
  // A daemon without the click source: the error is shown and the next press starts over.
  m.on_key(Key::kClick);
  sent = m.take_requests(0);
  m.on_reply(sent[0], "unknown source kind", 0);
  REQUIRE(m.message() == "unknown source kind");
  m.on_key(Key::kClick);
  REQUIRE(m.take_requests(0)[0].params["params"]["period_ms"] == 2000);

  // Closing with ticks playing and an output soloed: both aids are put back, an output the user had
  // muted before is left alone, and lags are not touched.
  ctl::TuneModel c;
  c.update(frame(Json::array({device("a", "A", 0), device("b", "B", 0), device("c", "C", 0, true)})), 0);
  c.on_key(Key::kClick);
  c.on_key(Key::kSolo);
  (void)c.take_requests(0);
  const auto closing = c.closing_requests();
  REQUIRE(closing.size() == 2);
  REQUIRE(closing[0].params == Json{{"id", "b"}, {"muted", false}});
  REQUIRE(closing[1].params == Json{{"kind", "loopback"}});
}

TEST_CASE("tune_06_a_frame_fits_its_terminal_and_carries_nothing_a_device_could_inject", "[apps][tune]") {
  ctl::TuneModel m;
  m.update(frame(Json::array({device("bluealsa:8C:FD:15:FA:0D:F1", "Rockerz 113", 500.0),
                              device("bluealsa:F8:BA:98:15:B9:C5", "Evil\x1b[2J\x07 name", 0.0, true)})),
           0);
  for (const auto& [cols, rows] : {std::pair{100, 40}, {80, 24}, {60, 20}, {30, 8}, {1, 1}}) {
    const auto text = ctl::render_tune(m, cols, rows, false);
    REQUIRE(text.find('\x1b') == std::string::npos);  // colour off: no escape at all, not even a device's
    REQUIRE(text.find('\x07') == std::string::npos);
    const auto lines = lines_of(text);
    REQUIRE(lines.size() <= static_cast<std::size_t>(rows));
    for (const auto& l : lines) REQUIRE(cells(l) <= static_cast<std::size_t>(cols));
  }
  const auto text = ctl::render_tune(m, 100, 40, false);
  for (const char* expected : {"HuygenSync", "earphones", "Rockerz 113", "Evil?[2J? name", "500 ms", "saved",
                               "not set", "MUTED", "held back 500 ms", "held back 0 ms", "[25]",
                               "0.52 ms apart", "bar: 0 to 1000 ms", "you hear last"}) {
    INFO(expected);
    REQUIRE(text.find(expected) != std::string::npos);
  }
  // In colour the only escapes are the renderer's own colour changes.
  const auto colored = ctl::render_tune(m, 100, 40, true);
  REQUIRE(colored.find("\x1b[") != std::string::npos);
  REQUIRE(colored.find("\x1b[2J") == std::string::npos);
  // No outputs: it says what to do instead of drawing an empty screen.
  ctl::TuneModel empty;
  REQUIRE(ctl::render_tune(empty, 80, 24, false).find("no outputs in the group") != std::string::npos);
}
