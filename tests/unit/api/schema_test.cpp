// The schema is the only description of the API's parameters: what it declares is what the daemon enforces,
// and what the repository documents.
#include "huysync/api/schema.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <fstream>
#include <functional>
#include <limits>
#include <set>
#include <sstream>

#include "support/api_harness.hpp"
#include "support/fake_entitlements.hpp"

using namespace huysync;
using namespace huysync::test;
using api::Json;
namespace param = api::param;

namespace {

std::string kind(const Json& r) { return ApiHarness::error_kind(r); }

struct BadRequest {
  std::string what;
  Json params;
  std::string kind;
  std::string names;  // the member the error must name
};

Json valid_object(const Json& specs);

// A value the schema accepts for `s`.
Json valid_value(const Json& s) {
  const std::string type = s["type"];
  if (type == "string") return "x";
  if (type == "number" || type == "integer") return s["min"];
  if (type == "boolean") return true;
  if (type == "choice") return s["choices"][0];
  if (type == "device_id") return "spk0";
  if (type == "object") return s.contains("fields") ? valid_object(s["fields"]) : Json::object();
  return Json::array();
}

Json valid_object(const Json& specs) {
  Json o = Json::object();
  for (const auto& s : specs) o[s["name"].get<std::string>()] = valid_value(s);
  return o;
}

// Every way the schema says one member can be wrong. `wrap` puts the object holding the member back into a
// whole request.
void bad_requests(const Json& specs, const std::function<Json(Json)>& wrap, std::vector<BadRequest>& out) {
  const Json base = valid_object(specs);
  auto add = [&](const Json& s, const std::string& what, Json value, const char* expect) {
    Json o = base;
    o[s["name"].get<std::string>()] = std::move(value);
    out.push_back({s["name"].get<std::string>() + ": " + what, wrap(std::move(o)), expect, s["name"]});
  };
  Json extra = base;
  extra["zz_not_declared"] = 1;
  out.push_back(
      {"a member that is not declared", wrap(std::move(extra)), "invalid_argument", "zz_not_declared"});

  for (const auto& s : specs) {
    const std::string name = s["name"];
    const std::string type = s["type"];
    if (s["required"] == true) {
      Json o = base;
      o.erase(name);
      out.push_back({name + ": missing", wrap(std::move(o)), "invalid_argument", name});
    }
    add(s, "wrong type", type == "string" || type == "choice" || type == "device_id" ? Json(5) : Json("x"),
        "invalid_argument");
    if (type == "number") {
      add(s, "below the minimum", s["min"].get<double>() - 1.0, "out_of_range");
      add(s, "above the maximum", s["max"].get<double>() + 1.0, "out_of_range");
    } else if (type == "integer") {
      add(s, "not a whole number", s["min"].get<double>() + 0.5, "invalid_argument");
      if (s["min"].get<std::int64_t>() > std::numeric_limits<std::int64_t>::min())
        add(s, "below the minimum", s["min"].get<std::int64_t>() - 1, "out_of_range");
      if (s["max"].get<std::int64_t>() < std::numeric_limits<std::int64_t>::max())
        add(s, "above the maximum", s["max"].get<std::int64_t>() + 1, "out_of_range");
    } else if (type == "string") {
      add(s, "too long", std::string(s["max_bytes"].get<std::size_t>() + 1, 'a'), "out_of_range");
    } else if (type == "choice") {
      add(s, "not one of the choices", "zz-not-a-choice", "out_of_range");
    } else if (type == "device_id") {
      add(s, "too long", std::string(129, 'a'), "out_of_range");
      add(s, "empty", "", "invalid_argument");
    } else if (type == "array") {
      const Json item = s.contains("fields") ? valid_object(s["fields"]) : Json("x");
      add(s, "too many items", Json(s["max_items"].get<std::size_t>() + 1, item), "out_of_range");
    }
    if (!s.contains("fields")) continue;
    const bool array = type == "array";
    bad_requests(
        s["fields"],
        [&](Json inner) {
          Json o = base;
          o[name] = array ? Json::array({std::move(inner)}) : std::move(inner);
          return wrap(std::move(o));
        },
        out);
  }
}

std::string read_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream s;
  s << in.rdbuf();
  return s.str();
}

}  // namespace

TEST_CASE("check accepts what a declaration allows and names what it does not", "[api][schema]") {
  const std::vector<api::ParamSpec> specs{
      param::device_id(),
      param::number("gain", 0.0, 2.0),
      param::integer("count", 1, 4).optional(),
      param::choice("mode", {"a", "b"}).optional(),
      param::array("bands", 2).optional().of({param::string("type", 8), param::number("q", 0.1, 10.0)}),
      param::object("opts").optional().of({param::boolean("on")}),
  };
  auto ok = api::check(specs, Json{{"id", "spk0"}, {"gain", 1.5}, {"count", 2}, {"opts", {{"on", true}}}});
  REQUIRE(ok);
  REQUIRE(ok->id() == DeviceId{"spk0"});
  REQUIRE(ok->num("gain") == 1.5);
  REQUIRE(ok->integer("count") == 2);
  REQUIRE_FALSE(ok->has("mode"));
  REQUIRE_FALSE(ok->opt_str("mode"));
  REQUIRE(ok->json("opts")["on"] == true);
  // null means "not sent", as it always has in this API.
  REQUIRE(api::check(specs, Json{{"id", "spk0"}, {"gain", 1.0}, {"count", nullptr}}));
  REQUIRE(api::check(specs, Json::object()).error().code == ErrorCode::kInvalidArgument);

  const auto bad = [&](Json p) { return api::check(specs, p).error().code; };
  REQUIRE(bad({{"id", "spk0"}, {"gain", 2.5}}) ==
          ErrorCode::kOutOfRange);  // finding 5: rejected, not clamped
  REQUIRE(bad({{"id", "spk0"}, {"gain", "loud"}}) == ErrorCode::kInvalidArgument);
  REQUIRE(bad({{"id", "spk0"}, {"gain", 1.0}, {"mode", "c"}}) == ErrorCode::kOutOfRange);
  REQUIRE(bad({{"id", "spk0"}, {"gain", 1.0}, {"opts", {{"on", 1}}}}) == ErrorCode::kInvalidArgument);
  const Json band{{"type", "peak"}, {"q", 1.0}};
  REQUIRE(api::check(specs, Json{{"id", "spk0"}, {"gain", 1.0}, {"bands", {band, band}}}));
  REQUIRE(bad({{"id", "spk0"}, {"gain", 1.0}, {"bands", {band, band, band}}}) == ErrorCode::kOutOfRange);
  const auto item =
      api::check(specs, Json{{"id", "spk0"}, {"gain", 1.0}, {"bands", {band, {{"type", "x"}}}}});
  REQUIRE(item.error().code == ErrorCode::kInvalidArgument);
  REQUIRE(item.error().message.find("bands") != std::string::npos);
}

TEST_CASE("every method is in the schema and rejects what the schema rejects", "[api][schema]") {
  ApiHarness h;
  const Json schema = h.call("api.schema")["result"];
  REQUIRE(schema["protocol"] == api::kProtocolVersion);
  std::set<std::string> names;
  int checked = 0;
  for (const auto& m : schema["methods"]) {
    const std::string name = m["name"];
    REQUIRE(names.insert(name).second);
    REQUIRE_FALSE(m["summary"].get<std::string>().empty());
    REQUIRE(m["feature"] == name.substr(0, name.find('.')));
    std::vector<BadRequest> bad;
    bad_requests(m["params"], [](Json o) { return o; }, bad);
    for (const auto& b : bad) {
      INFO(name << ", " << b.what << ": " << b.params.dump().substr(0, 200));
      const Json r = h.call(name, b.params);
      REQUIRE(kind(r) == b.kind);
      // The refusal is about this member, not about something else in the request.
      REQUIRE(r["error"]["message"].get<std::string>().find(b.names) != std::string::npos);
      ++checked;
    }
  }
  // Nothing the harness can be asked is missing from the schema, and the schema lists itself.
  const auto registered = h.server().executor().methods();
  for (const auto& m : registered) REQUIRE(names.contains(m.name));
  REQUIRE(names.size() == registered.size());
  REQUIRE(names.contains("api.schema"));
  REQUIRE(names.contains("state.get"));
  REQUIRE(checked > 150);
  // Not one of those requests reached a handler.
  REQUIRE(h.engine().outputs().empty());
  REQUIRE_FALSE(h.shutdown_requested);

  std::set<std::string> events;
  for (const auto& e : schema["events"]) {
    REQUIRE(events.insert(e["type"].get<std::string>()).second);
    REQUIRE_FALSE(e["summary"].get<std::string>().empty());
  }
  REQUIRE(events.contains("state"));
}

TEST_CASE("a feature the entitlements do not include is refused before its handler runs", "[api][schema]") {
  FakeEntitlements ent;
  ent.denied = {"output"};
  api::Services extra;
  extra.entitlements = &ent;
  ApiHarness h(extra);
  REQUIRE(kind(h.call("group.add", {{"id", "spk0"}, {"calibrate", false}})) == "ok");
  REQUIRE(ent.asked > 0);
  const auto before = h.call("state.get")["result"]["outputs"]["spk0"];
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk0"}, {"gain", 0.5}})) == "permission");
  REQUIRE(kind(h.call("output.mute", {{"id", "spk0"}, {"muted", true}})) == "permission");
  REQUIRE(h.call("state.get")["result"]["outputs"]["spk0"] == before);
  // The check comes before validation: a request for a feature that is not included is not examined.
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk0"}})) == "permission");
  ent.denied.clear();
  REQUIRE(kind(h.call("output.set_gain", {{"id", "spk0"}, {"gain", 0.5}})) == "ok");
}

// docs/api-schema.json and docs/API.md are what clients are generated from and what people read. They are
// the daemon's own answer, kept in the repository: scripts/update_api_docs.sh rewrites them.
TEST_CASE("the committed API reference is what the daemon declares", "[api][schema]") {
  ApiHarness h;
  const std::string json = h.call("api.schema")["result"].dump(2) + "\n";
  const std::string markdown =
      h.call("api.schema", {{"format", "markdown"}})["result"]["markdown"].get<std::string>();
  const std::string dir = std::string(HUYSYNC_SOURCE_DIR) + "/docs/";
  if (const char* update = std::getenv("HUYSYNC_UPDATE_API_DOCS"); update != nullptr && *update == '1') {
    std::ofstream(dir + "api-schema.json", std::ios::binary) << json;
    std::ofstream(dir + "API.md", std::ios::binary) << markdown;
  }
  INFO("run scripts/update_api_docs.sh and commit the result");
  // Compared as a whole: a failure should say which file is stale, not print both documents.
  const bool json_is_current = read_file(dir + "api-schema.json") == json;
  const bool markdown_is_current = read_file(dir + "API.md") == markdown;
  REQUIRE(json_is_current);
  REQUIRE(markdown_is_current);
}
