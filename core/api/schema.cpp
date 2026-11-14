#include "huysync/api/schema.hpp"

#include "huysync/api/params.hpp"

namespace huysync::api {
namespace {

// Reads one declared member through the reader, which keeps the first problem.
void read_one(ParamReader& r, const ParamSpec& s) {
  switch (s.type) {
    case ParamType::kString:
      (void)r.string(s.name, s.max_size, s.required);
      return;
    case ParamType::kNumber:
      (void)r.number(s.name, s.min, s.max, s.required);
      return;
    case ParamType::kInteger:
      (void)r.integer(s.name, s.int_min, s.int_max, s.required);
      return;
    case ParamType::kBoolean:
      (void)r.boolean(s.name, s.required);
      return;
    case ParamType::kChoice: {
      const std::vector<std::string_view> choices(s.choices.begin(), s.choices.end());
      (void)r.choice(s.name, choices, s.required);
      return;
    }
    case ParamType::kDeviceId:
      (void)r.device_id(s.name, s.required);
      return;
    case ParamType::kObject: {
      const auto o = r.object(s.name, s.required);
      if (o && !s.fields.empty()) {
        if (auto inner = check(s.fields, *o); !inner) r.reject(inner.error().code, inner.error().message);
      }
      return;
    }
    case ParamType::kArray: {
      const auto a = r.array(s.name, s.max_size, s.required);
      if (!a || s.fields.empty()) return;
      for (const auto& item : *a) {
        if (auto inner = check(s.fields, item); !inner) {
          r.reject(inner.error().code, "'" + s.name + "': " + inner.error().message);
          return;
        }
      }
      return;
    }
  }
}

Json param_json(const ParamSpec& s) {
  Json j{{"name", s.name}, {"type", std::string(to_string(s.type))}, {"required", s.required}};
  if (s.type == ParamType::kNumber) {
    j["min"] = s.min;
    j["max"] = s.max;
  } else if (s.type == ParamType::kInteger) {
    j["min"] = s.int_min;
    j["max"] = s.int_max;
  } else if (s.type == ParamType::kString) {
    j["max_bytes"] = s.max_size;
  } else if (s.type == ParamType::kArray) {
    j["max_items"] = s.max_size;
  } else if (s.type == ParamType::kChoice) {
    j["choices"] = s.choices;
  }
  if (!s.fields.empty()) {
    Json fields = Json::array();
    for (const auto& f : s.fields) fields.push_back(param_json(f));
    j["fields"] = std::move(fields);
  }
  if (!s.doc.empty()) j["doc"] = s.doc;
  return j;
}

std::string trimmed(double v) {
  std::string s = std::to_string(v);
  s.erase(s.find_last_not_of('0') + 1);
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s;
}

std::string constraint(const ParamSpec& s) {
  switch (s.type) {
    case ParamType::kNumber:
      return trimmed(s.min) + " to " + trimmed(s.max);
    case ParamType::kInteger:
      return std::to_string(s.int_min) + " to " + std::to_string(s.int_max);
    case ParamType::kString:
      return "at most " + std::to_string(s.max_size) + " bytes";
    case ParamType::kArray:
      return "at most " + std::to_string(s.max_size) + " items";
    case ParamType::kChoice: {
      std::string list;
      for (const auto& c : s.choices) list += (list.empty() ? "`" : ", `") + c + "`";
      return list;
    }
    case ParamType::kDeviceId:
      return "1 to 128 printable characters";
    case ParamType::kBoolean:
    case ParamType::kObject:
      return "";
  }
  return "";
}

void markdown_rows(std::string& out, std::span<const ParamSpec> specs, const std::string& prefix) {
  for (const auto& s : specs) {
    out += "| `" + prefix + s.name + "` | " + std::string(to_string(s.type)) + " | " +
           (s.required ? "yes" : "no") + " | " + constraint(s) + " | " + s.doc + " |\n";
    const std::string inner = prefix + s.name + (s.type == ParamType::kArray ? "[]." : ".");
    markdown_rows(out, s.fields, inner);
  }
}

}  // namespace

std::string_view to_string(ParamType t) noexcept {
  switch (t) {
    case ParamType::kString:
      return "string";
    case ParamType::kNumber:
      return "number";
    case ParamType::kInteger:
      return "integer";
    case ParamType::kBoolean:
      return "boolean";
    case ParamType::kChoice:
      return "choice";
    case ParamType::kObject:
      return "object";
    case ParamType::kArray:
      return "array";
    case ParamType::kDeviceId:
      return "device_id";
  }
  return "unknown";
}

ParamSpec ParamSpec::optional() && {
  required = false;
  return std::move(*this);
}

ParamSpec ParamSpec::of(std::vector<ParamSpec> members) && {
  fields = std::move(members);
  return std::move(*this);
}

ParamSpec ParamSpec::note(std::string text) && {
  doc = std::move(text);
  return std::move(*this);
}

namespace param {

ParamSpec string(std::string name, std::size_t max_bytes) {
  ParamSpec s;
  s.name = std::move(name);
  s.type = ParamType::kString;
  s.max_size = max_bytes;
  return s;
}

ParamSpec number(std::string name, double min, double max) {
  ParamSpec s;
  s.name = std::move(name);
  s.type = ParamType::kNumber;
  s.min = min;
  s.max = max;
  return s;
}

ParamSpec integer(std::string name, std::int64_t min, std::int64_t max) {
  ParamSpec s;
  s.name = std::move(name);
  s.type = ParamType::kInteger;
  s.int_min = min;
  s.int_max = max;
  return s;
}

ParamSpec boolean(std::string name) {
  ParamSpec s;
  s.name = std::move(name);
  s.type = ParamType::kBoolean;
  return s;
}

ParamSpec choice(std::string name, std::vector<std::string> choices) {
  ParamSpec s;
  s.name = std::move(name);
  s.type = ParamType::kChoice;
  s.choices = std::move(choices);
  return s;
}

ParamSpec object(std::string name) {
  ParamSpec s;
  s.name = std::move(name);
  s.type = ParamType::kObject;
  return s;
}

ParamSpec array(std::string name, std::size_t max_items) {
  ParamSpec s;
  s.name = std::move(name);
  s.type = ParamType::kArray;
  s.max_size = max_items;
  return s;
}

ParamSpec device_id(std::string name) {
  ParamSpec s;
  s.name = std::move(name);
  s.type = ParamType::kDeviceId;
  s.max_size = 128;
  return s;
}

}  // namespace param

std::string_view MethodSpec::feature() const noexcept {
  const std::string_view n = name;
  return n.substr(0, n.find('.'));
}

bool Args::has(std::string_view name) const {
  const auto it = params_.find(name);
  return it != params_.end() && !it->is_null();
}

const Json& Args::json(std::string_view name) const { return params_.at(name); }
const std::string& Args::str(std::string_view name) const { return json(name).get_ref<const std::string&>(); }
double Args::num(std::string_view name) const { return json(name).get<double>(); }
std::int64_t Args::integer(std::string_view name) const { return json(name).get<std::int64_t>(); }
bool Args::flag(std::string_view name) const { return json(name).get<bool>(); }
DeviceId Args::id(std::string_view name) const { return DeviceId{str(name)}; }

std::optional<std::string> Args::opt_str(std::string_view name) const {
  if (!has(name)) return std::nullopt;
  return str(name);
}
std::optional<double> Args::opt_num(std::string_view name) const {
  if (!has(name)) return std::nullopt;
  return num(name);
}
std::optional<bool> Args::opt_flag(std::string_view name) const {
  if (!has(name)) return std::nullopt;
  return flag(name);
}
std::optional<Json> Args::opt_json(std::string_view name) const {
  if (!has(name)) return std::nullopt;
  return json(name);
}

Result<Args> check(std::span<const ParamSpec> specs, const Json& params) {
  ParamReader r(params);
  for (const auto& s : specs) read_one(r, s);
  if (auto s = r.finish(); !s) return s.error();
  return Args(params);
}

Json schema_json(std::span<const MethodSpec> methods, std::span<const EventSpec> events) {
  Json ms = Json::array();
  for (const auto& m : methods) {
    Json params = Json::array();
    for (const auto& p : m.params) params.push_back(param_json(p));
    ms.push_back(Json{{"name", m.name},
                      {"summary", m.summary},
                      {"feature", std::string(m.feature())},
                      {"params", std::move(params)}});
  }
  Json es = Json::array();
  for (const auto& e : events) es.push_back(Json{{"type", e.type}, {"summary", e.summary}});
  return Json{{"protocol", kProtocolVersion}, {"methods", std::move(ms)}, {"events", std::move(es)}};
}

std::string schema_markdown(std::span<const MethodSpec> methods, std::span<const EventSpec> events) {
  std::string out =
      "# HuygenSync API reference\n\n"
      "Generated from the daemon's own declarations (`huysyncctl api-schema --markdown`); do "
      "not edit by hand. The\nmessage format is described in `docs/ARCHITECTURE.md`, section "
      "12.\n\n## Methods\n";
  for (const auto& m : methods) {
    out += "\n### `" + m.name + "`\n\n" + m.summary + "\n";
    if (m.params.empty()) {
      out += "\nNo parameters.\n";
      continue;
    }
    out += "\n| Parameter | Type | Required | Allowed | Notes |\n| --- | --- | --- | --- | --- |\n";
    markdown_rows(out, m.params, "");
  }
  out +=
      "\n## Events\n\nSent to every client as `event` notifications; `type` says which.\n\n"
      "| Type | Meaning |\n| --- | --- |\n";
  for (const auto& e : events) out += "| `" + e.type + "` | " + e.summary + " |\n";
  return out;
}

}  // namespace huysync::api
