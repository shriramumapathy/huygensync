// Replies given later (CommandExecutor's Respond), and group.add built on them: adding a speaker finds and
// opens its device off the control thread, so it never holds up the requests behind it.
#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <latch>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "huysync/api/command_executor.hpp"
#include "huysync/util/fake_clock.hpp"

#include "support/api_harness.hpp"

using namespace huysync;
using namespace huysync::api;
using huysync::test::ApiHarness;
using namespace std::chrono_literals;

namespace {

Json parsed(const std::string& s) { return Json::parse(s); }

std::string req(int id, const std::string& method) {
  return dump(Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}});
}

std::string kind(const Json& r) { return ApiHarness::error_kind(r); }

// The reply to a request posted earlier: the harness files replies to other requests with the events.
Json answer(ApiHarness& h, int id) {
  if (auto r = h.response(id); !r.is_null()) return r;
  for (const auto& e : h.events())
    if (e.contains("id") && e["id"] == id) return e;
  return Json();
}

}  // namespace

TEST_CASE("executor_14_a_deferred_reply_carries_its_request_id", "[api]") {
  util::FakeClock clock;
  CommandExecutor ex(clock, /*threaded=*/false);
  Respond later;
  ex.register_method({"test.later", "", {}}, [&](const Args&, const CallContext& c) -> Result<Json> {
    later = c.defer();
    return Json{{"ignored", true}};  // a deferred call's own return value is not the reply
  });
  std::vector<std::string> replies;
  ex.submit(1, req(7, "test.later"), [&](std::string r) { replies.push_back(std::move(r)); });
  ex.run_pending();
  REQUIRE(replies.empty());
  later(Json{{"done", 1}});
  REQUIRE(replies.size() == 1);
  REQUIRE(parsed(replies[0])["id"] == 7);
  REQUIRE(parsed(replies[0])["result"]["done"] == 1);
  later(Json{{"done", 2}});  // once only
  REQUIRE(replies.size() == 1);
  // The time to the reply is kept apart from the time the control thread was held.
  REQUIRE(ex.timings().at("test.later").deferred == 1);
}

TEST_CASE("executor_15_a_deferred_call_does_not_hold_up_another_clients_request", "[api]") {
  util::FakeClock clock;
  CommandExecutor ex(clock, /*threaded=*/true);
  std::latch go(1);
  std::jthread worker;
  ex.register_method({"test.slow", "", {}}, [&](const Args&, const CallContext& c) -> Result<Json> {
    // The slow part runs elsewhere and posts its answer back to the control thread.
    worker = std::jthread([&ex, &go, respond = c.defer()] {
      go.wait();
      ex.post([respond] { respond(Json{{"slow", true}}); });
    });
    return Json::object();
  });
  ex.register_method({"test.fast", "", {}},
                     [](const Args&, const CallContext&) -> Result<Json> { return Json{{"fast", true}}; });
  ex.start();
  std::mutex m;
  std::vector<Json> got;
  const auto keep = [&](std::string r) {
    const std::lock_guard lock(m);
    got.push_back(parsed(r));
  };
  ex.submit(1, req(1, "test.slow"), keep);
  ex.submit(2, req(2, "test.fast"), keep);
  for (;;) {
    {
      const std::lock_guard lock(m);
      if (!got.empty()) break;
    }
    std::this_thread::yield();
  }
  {
    const std::lock_guard lock(m);
    REQUIRE(got.size() == 1);
    REQUIRE(got[0]["id"] == 2);  // answered while the slow one is still out
  }
  go.count_down();
  for (;;) {
    {
      const std::lock_guard lock(m);
      if (got.size() == 2) break;
    }
    std::this_thread::yield();
  }
  worker.join();
  ex.stop();
  REQUIRE(got[1]["id"] == 1);
  REQUIRE(got[1]["result"]["slow"] == true);
}

TEST_CASE("executor_16_a_reply_never_given_answers_cancelled", "[api]") {
  util::FakeClock clock;
  CommandExecutor ex(clock, /*threaded=*/false);
  std::optional<Respond> held;
  ex.register_method({"test.later", "", {}}, [&](const Args&, const CallContext& c) -> Result<Json> {
    held = c.defer();
    return Json::object();
  });
  std::vector<std::string> replies;
  ex.submit(1, req(3, "test.later"), [&](std::string r) { replies.push_back(std::move(r)); });
  ex.run_pending();
  REQUIRE(replies.empty());
  held.reset();  // the work was dropped (the daemon stopping): the client is not left waiting
  REQUIRE(replies.size() == 1);
  REQUIRE(parsed(replies[0])["id"] == 3);
  REQUIRE(parsed(replies[0])["error"]["data"]["kind"] == "cancelled");
}

TEST_CASE("group_add_01_a_joining_output_is_listed_and_then_added", "[api]") {
  ApiHarness h;
  const int add = h.post("group.add", {{"id", "spk0"}, {"calibrate", false}});
  // Runs on the control thread right after the add was taken in, before its device is opened.
  const auto st = h.call("state.get");
  const auto joining = st["result"]["group"]["joining"];
  REQUIRE(joining.size() == 1);
  REQUIRE(joining[0]["id"] == "spk0");
  const auto r = answer(h, add);
  REQUIRE_FALSE(r.is_null());
  REQUIRE(kind(r) == "ok");
  REQUIRE(r["result"]["id"] == "spk0");
  REQUIRE(h.engine().output(DeviceId{"spk0"}));
  REQUIRE(h.call("state.get")["result"]["group"]["joining"].empty());
}

TEST_CASE("group_add_02_adding_an_output_twice_while_it_joins_is_refused", "[api]") {
  ApiHarness h;
  const int first = h.post("group.add", {{"id", "spk0"}, {"calibrate", false}});
  const auto again = h.call("group.add", {{"id", "spk0"}, {"calibrate", false}});
  REQUIRE(kind(again) == "already_exists");
  REQUIRE(kind(answer(h, first)) == "ok");
  REQUIRE(h.engine().outputs().size() == 1);
}

TEST_CASE("group_add_03_taking_out_a_joining_output_cancels_it_and_closes_its_device", "[api]") {
  ApiHarness h;
  auto probe = std::make_shared<backends::fake::FakeOutputProbe>();
  auto c = test::fake_config("late", 48000, 0, 20ms);
  c.probe = probe;
  h.provider().add(c);
  const int add = h.post("group.add", {{"id", "late"}, {"calibrate", false}});
  const auto removed = h.call("group.remove", {{"id", "late"}});
  REQUIRE(kind(removed) == "ok");
  REQUIRE(removed["result"]["cancelled_add"] == true);
  REQUIRE(kind(answer(h, add)) == "cancelled");
  REQUIRE_FALSE(h.engine().output(DeviceId{"late"}));
  REQUIRE(probe->destroyed.load());  // found and dropped, never left open
}

TEST_CASE("group_add_04_a_profile_loaded_meanwhile_wins_over_an_add_still_opening", "[api]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "spk1"}, {"calibrate", false}})) == "ok");
  REQUIRE(kind(h.call("group.save_profile", {{"name", "Kitchen"}})) == "ok");
  REQUIRE(kind(h.call("group.remove", {{"id", "spk1"}})) == "ok");
  const int add = h.post("group.add", {{"id", "spk0"}, {"calibrate", false}});
  const auto loaded = h.call("group.load_profile", {{"name", "Kitchen"}});
  REQUIRE(kind(loaded) == "ok");
  REQUIRE(loaded["result"]["missing"].empty());
  REQUIRE(kind(answer(h, add)) == "cancelled");
  const auto outs = h.engine().outputs();
  REQUIRE(outs.size() == 1);
  REQUIRE(outs[0].id == DeviceId{"spk1"});
}

TEST_CASE("group_add_05_a_profile_opens_its_members_off_the_control_thread_and_replies_once", "[api]") {
  ApiHarness h;
  for (const char* id : {"spk0", "spk1", "spk2"})
    REQUIRE(kind(h.call("group.add", {{"id", id}, {"calibrate", false}})) == "ok");
  REQUIRE(kind(h.call("group.save_profile", {{"name", "All"}})) == "ok");
  h.provider().remove(DeviceId{"spk2"});  // gone since: reported missing, the rest join
  h.events().clear();
  const auto loaded = h.call("group.load_profile", {{"name", "All"}});
  REQUIRE(kind(loaded) == "ok");
  REQUIRE(loaded["result"]["missing"] == Json::array({"spk2"}));
  REQUIRE(h.engine().outputs().size() == 2);
  // One answer for the request, not one per member.
  int answers = 0;
  for (const auto& e : h.events())
    if (e.contains("id") && e["id"] == loaded["id"]) ++answers;
  REQUIRE(answers == 0);
}

TEST_CASE("group_add_06_an_output_that_is_not_there_is_not_found", "[api]") {
  ApiHarness h;
  REQUIRE(kind(h.call("group.add", {{"id", "nowhere"}})) == "not_found");
  REQUIRE(h.call("state.get")["result"]["group"]["joining"].empty());
}
