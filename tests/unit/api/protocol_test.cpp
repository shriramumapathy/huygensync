#include "huysync/api/protocol.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "huysync/api/params.hpp"

using namespace huysync;
using namespace huysync::api;

TEST_CASE("a well-formed request parses", "[api]") {
  auto r = parse_request(R"({"jsonrpc":"2.0","huysync":1,"id":7,"method":"engine.status","params":{}})");
  REQUIRE(r.ok());
  REQUIRE(r->method == "engine.status");
  REQUIRE(r->id == 7);
  auto n = parse_request(R"({"jsonrpc":"2.0","method":"telemetry.unsubscribe"})");
  REQUIRE(n.ok());
  REQUIRE(n->id.is_null());
}

TEST_CASE("malformed input corpus is rejected without crashing", "[api]") {
  std::vector<std::string> corpus{
      "",
      "{",
      R"({"jsonrpc":"2.0","id":1,"method":"engine.st)",                           // truncated
      "[1,2,3]",                                                                  // not an object
      R"({"jsonrpc":"1.0","id":1,"method":"x"})",                                 // wrong version
      R"({"jsonrpc":"2.0","huysync":99,"id":1,"method":"x"})",                    // wrong protocol
      R"({"jsonrpc":"2.0","id":1,"method":42})",                                  // wrong type
      R"({"jsonrpc":"2.0","id":{"a":1},"method":"x"})",                           // id of wrong type
      R"({"jsonrpc":"2.0","id":1,"method":"x","params":[1]})",                    // params not an object
      R"({"jsonrpc":"2.0","id":1,"method":"x","extra":true})",                    // unknown member
      R"({"jsonrpc":"2.0","id":1e999,"method":"x"})",                             // huge number
      R"({"jsonrpc":"2.0","id":1,"method":")" + std::string(100, 'm') + R"("})",  // long method
      "\xff\xfe{\"jsonrpc\":\"2.0\"}",                                            // garbage bytes
      R"({"jsonrpc":"2.0","id":1,"method":"x","params":{"a":"\ud800"}})",         // lone surrogate
  };
  std::string deep = R"({"jsonrpc":"2.0","id":1,"method":"x","params":{"a":)";
  for (int i = 0; i < 100000; ++i) deep += "[";
  corpus.push_back(deep);
  corpus.push_back(std::string(kMaxMessageBytes + 1, ' '));
  for (const auto& text : corpus) {
    RpcError e;
    const auto r = parse_request(text, &e);
    INFO(text.substr(0, 80));
    REQUIRE_FALSE(r.ok());
    REQUIRE(e.code < 0);
  }
}

TEST_CASE("finding_04_json_is_escaped", "[api][regression]") {
  // v12 built telemetry with snprintf and did not escape device names, which nearby devices control.
  // Every output here goes through the JSON library; even invalid UTF-8 is replaced, never passed on.
  const std::string hostile = std::string("Evil\"},{\"injected\":true,\"x\":\"\n\t\\") + "\xC3\x28" + "\x01";
  const Json event = make_event("device_state", Json{{"name", hostile}});
  const std::string text = dump(event);
  const Json back = Json::parse(text);  // valid JSON
  REQUIRE(back["params"].size() == 2);  // no injected members
  REQUIRE_FALSE(back["params"].contains("injected"));
  REQUIRE(back["params"]["name"].get<std::string>().starts_with("Evil\"},{"));
  REQUIRE(text.find('\n') == std::string::npos);  // newline-delimited framing stays intact
}

TEST_CASE("responses and errors follow the envelope", "[api]") {
  const Json ok = make_response(3, Json{{"a", 1}});
  REQUIRE(ok["jsonrpc"] == "2.0");
  REQUIRE(ok["huysync"] == kProtocolVersion);
  REQUIRE(ok["result"]["a"] == 1);
  const Json err =
      make_error("x", rpc_code_for(ErrorCode::kOutOfRange), Error{ErrorCode::kOutOfRange, "too big"});
  REQUIRE(err["error"]["code"] == kInvalidParams);
  REQUIRE(err["error"]["data"]["kind"] == "out_of_range");
}

TEST_CASE("ParamReader checks types, ranges and unknown fields", "[api]") {
  {
    ParamReader r(Json{{"gain", 0.5}, {"id", "a"}});
    REQUIRE(r.number("gain", 0, 4) == 0.5);
    REQUIRE(r.string("id") == "a");
    REQUIRE(r.finish().ok());
  }
  {
    ParamReader r(Json{{"gain", 5.0}});
    REQUIRE_FALSE(r.number("gain", 0, 4).has_value());
    REQUIRE(r.finish().error().code == ErrorCode::kOutOfRange);
  }
  {
    ParamReader r(Json{{"gain", "loud"}});
    REQUIRE_FALSE(r.number("gain", 0, 4).has_value());
    REQUIRE(r.finish().error().code == ErrorCode::kInvalidArgument);
  }
  {
    ParamReader r(Json{{"gain", 1.0}, {"sneaky", 1}});
    REQUIRE(r.number("gain", 0, 4).has_value());
    REQUIRE(r.finish().error().message.find("sneaky") != std::string::npos);
  }
  {
    ParamReader r(Json{{"n", 18446744073709551615ULL}});
    REQUIRE_FALSE(r.integer("n", 0, 10).has_value());
  }
  {
    ParamReader r(Json::object());
    REQUIRE_FALSE(r.boolean("on").has_value());
    REQUIRE(r.finish().error().message.find("missing") != std::string::npos);
  }
  {
    ParamReader r(Json{{"route", "sideways"}});
    REQUIRE_FALSE(r.choice("route", {"stereo", "mono"}).has_value());
    REQUIRE(r.finish().error().code == ErrorCode::kOutOfRange);
  }
}
