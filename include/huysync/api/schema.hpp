// Schema: every API method's parameters, declared once as data.
// Contract: the declaration given at registration is the only description of a method's parameters. The
// executor validates each request against it before the handler runs (finding 5: out-of-range input is
// rejected, not clamped), `api.schema` exports it, and the web client and docs/API.md are generated from
// that export. A handler reads its parameters from Args, which only ever holds a validated request.
// Thread-safety: value types and pure functions. Not real-time safe.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/api/protocol.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

enum class ParamType { kString, kNumber, kInteger, kBoolean, kChoice, kObject, kArray, kDeviceId };
std::string_view to_string(ParamType t) noexcept;

struct ParamSpec {
  std::string name;
  ParamType type = ParamType::kString;
  bool required = true;
  double min = 0.0;  // kNumber
  double max = 0.0;
  std::int64_t int_min = 0;  // kInteger
  std::int64_t int_max = 0;
  std::size_t max_size = 256;        // kString: bytes; kArray: items
  std::vector<std::string> choices;  // kChoice
  // kObject: its members; kArray: the members of each item. Empty: the handler checks the contents.
  std::vector<ParamSpec> fields;
  std::string doc;

  [[nodiscard]] ParamSpec optional() &&;
  [[nodiscard]] ParamSpec of(std::vector<ParamSpec> members) &&;
  [[nodiscard]] ParamSpec note(std::string text) &&;
};

// Builders, so a declaration reads like the parameter list it is.
namespace param {
ParamSpec string(std::string name, std::size_t max_bytes = 256);
ParamSpec number(std::string name, double min, double max);
ParamSpec integer(std::string name, std::int64_t min, std::int64_t max);
ParamSpec boolean(std::string name);
ParamSpec choice(std::string name, std::vector<std::string> choices);
ParamSpec object(std::string name);
ParamSpec array(std::string name, std::size_t max_items);
// 1..128 printable ASCII characters.
ParamSpec device_id(std::string name = "id");
}  // namespace param

struct MethodSpec {
  std::string name;  // "<area>.<verb>"
  std::string summary;
  std::vector<ParamSpec> params;

  // The area, which is also the name the entitlement check is asked about.
  [[nodiscard]] std::string_view feature() const noexcept;
};

struct EventSpec {
  std::string type;
  std::string summary;
};

// A request's parameters after validation. Accessors for a parameter that is absent (an optional one that
// was not sent) throw; ask has() first or use the opt_ forms.
class Args {
 public:
  Args() = default;
  explicit Args(Json params) : params_(std::move(params)) {}

  [[nodiscard]] bool has(std::string_view name) const;
  [[nodiscard]] const std::string& str(std::string_view name) const;
  [[nodiscard]] double num(std::string_view name) const;
  [[nodiscard]] std::int64_t integer(std::string_view name) const;
  [[nodiscard]] bool flag(std::string_view name) const;
  [[nodiscard]] const Json& json(std::string_view name) const;
  [[nodiscard]] DeviceId id(std::string_view name = "id") const;

  [[nodiscard]] std::optional<std::string> opt_str(std::string_view name) const;
  [[nodiscard]] std::optional<double> opt_num(std::string_view name) const;
  [[nodiscard]] std::optional<bool> opt_flag(std::string_view name) const;
  [[nodiscard]] std::optional<Json> opt_json(std::string_view name) const;
  // The whole validated request, for handlers that read a group of optional members at once.
  [[nodiscard]] const Json& raw() const noexcept { return params_; }

 private:
  Json params_ = Json::object();
};

// Every event type the daemon sends, for the schema.
const std::vector<EventSpec>& event_catalogue();

// Validates `params` against `specs`: types, ranges, required members, and no member that is not declared.
// The first problem is reported: kInvalidArgument for a missing, unknown or wrongly typed member,
// kOutOfRange for a value outside its range.
Result<Args> check(std::span<const ParamSpec> specs, const Json& params);

// {"protocol": 1, "methods": [{"name", "summary", "feature", "params": [...]}], "events": [...]}
Json schema_json(std::span<const MethodSpec> methods, std::span<const EventSpec> events);
// The same as a Markdown reference (docs/API.md).
std::string schema_markdown(std::span<const MethodSpec> methods, std::span<const EventSpec> events);

}  // namespace huysync::api
