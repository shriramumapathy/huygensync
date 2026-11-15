#include "huysync/config/profile_store.hpp"

#include <algorithm>
#include <sstream>

#include <toml++/toml.hpp>

namespace huysync::config {
namespace {

// Generic JSON <-> TOML for the shapes profiles use: objects, arrays, strings, numbers, booleans.
Result<toml::table> to_table(const api::Json& j);

Result<std::unique_ptr<toml::node>> to_node(const api::Json& j) {
  if (j.is_string()) return std::unique_ptr<toml::node>(new toml::value<std::string>(j.get<std::string>()));
  if (j.is_boolean()) return std::unique_ptr<toml::node>(new toml::value<bool>(j.get<bool>()));
  if (j.is_number_integer()) return std::unique_ptr<toml::node>(new toml::value<int64_t>(j.get<int64_t>()));
  if (j.is_number()) return std::unique_ptr<toml::node>(new toml::value<double>(j.get<double>()));
  if (j.is_object()) {
    auto t = to_table(j);
    if (!t) return t.error();
    return std::unique_ptr<toml::node>(new toml::table(std::move(*t)));
  }
  if (j.is_array()) {
    auto arr = std::make_unique<toml::array>();
    for (const auto& e : j) {
      auto n = to_node(e);
      if (!n) return n.error();
      arr->push_back(std::move(**n));
    }
    return std::unique_ptr<toml::node>(std::move(arr));
  }
  return Error{ErrorCode::kInvalidArgument, "profile contains a value TOML cannot hold"};
}

Result<toml::table> to_table(const api::Json& j) {
  toml::table t;
  for (const auto& [k, v] : j.items()) {
    auto n = to_node(v);
    if (!n) return n.error();
    t.insert(k, std::move(**n));
  }
  return t;
}

api::Json from_node(const toml::node& n) {
  if (const auto* t = n.as_table()) {
    api::Json o = api::Json::object();
    for (const auto& [k, v] : *t) o[std::string(k.str())] = from_node(v);
    return o;
  }
  if (const auto* a = n.as_array()) {
    api::Json arr = api::Json::array();
    for (const auto& e : *a) arr.push_back(from_node(e));
    return arr;
  }
  if (auto s = n.value_exact<std::string>()) return *s;
  if (auto b = n.value_exact<bool>()) return *b;
  if (auto i = n.value_exact<int64_t>()) return *i;
  if (auto d = n.value_exact<double>()) return *d;
  return nullptr;
}

bool valid_name(std::string_view name) {
  return !name.empty() && name.size() <= 64 &&
         std::all_of(name.begin(), name.end(), [](char c) { return c >= 0x20 && c <= 0x7E; });
}

}  // namespace

Result<std::string> profile_to_toml(const api::Json& profile) {
  if (!profile.is_object()) return Error{ErrorCode::kInvalidArgument, "profile must be an object"};
  auto t = to_table(profile);
  if (!t) return t.error();
  t->insert_or_assign("schema", kProfileSchema);
  std::ostringstream out;
  out << *t << "\n";
  return out.str();
}

Result<api::Json> profile_from_toml(std::string_view text) {
  toml::parse_result parsed = toml::parse(text);
  if (!parsed) {
    return Error{ErrorCode::kCorrupt, "profile is not valid TOML (line " +
                                          std::to_string(parsed.error().source().begin.line) +
                                          "): " + std::string(parsed.error().description())};
  }
  api::Json j = from_node(parsed.table());
  if (!j.contains("schema") || !j["schema"].is_number_integer()) {
    return Error{ErrorCode::kCorrupt, "profile has no schema number"};
  }
  if (j["schema"].get<int64_t>() != kProfileSchema) {
    return Error{ErrorCode::kUnsupported, "profile schema is newer than this build"};
  }
  j.erase("schema");
  if (!j.contains("name") || !j["name"].is_string() || !j.contains("members") || !j["members"].is_array()) {
    return Error{ErrorCode::kCorrupt, "profile is missing its name or members (truncated?)"};
  }
  return j;
}

std::string TomlProfileStore::file_key(std::string_view name, std::string_view dir) {
  std::string slug;
  for (const char c : name) {
    const bool ok =
        (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    slug.push_back(ok ? c : '_');
  }
  // Names that differ only in punctuation must not collide: append a short hash of the exact name.
  std::uint32_t h = 2166136261U;
  for (const char c : name) h = (h ^ static_cast<unsigned char>(c)) * 16777619U;
  char hex[9];
  for (int i = 0; i < 8; ++i) hex[i] = "0123456789abcdef"[(h >> (28 - 4 * i)) & 0xF];
  hex[8] = '\0';
  return std::string(dir) + "/" + slug.substr(0, 48) + "-" + hex + ".toml";
}

Status TomlProfileStore::save(const std::string& name, const api::Json& profile) {
  if (!valid_name(name))
    return Error{ErrorCode::kInvalidArgument, "profile name must be 1..64 printable characters"};
  api::Json p = profile;
  p["name"] = name;
  auto text = profile_to_toml(p);
  if (!text) return text.error();
  return store_.write(file_key(name, dir_), *text);
}

Result<api::Json> TomlProfileStore::load(const std::string& name) {
  if (!valid_name(name))
    return Error{ErrorCode::kInvalidArgument, "profile name must be 1..64 printable characters"};
  auto text = store_.read(file_key(name, dir_));
  if (!text) {
    if (text.error().code == ErrorCode::kNotFound) return Error{ErrorCode::kNotFound, "no such profile"};
    return text.error();
  }
  auto j = profile_from_toml(*text);
  if (!j) return j.error();
  if ((*j)["name"] != name) return Error{ErrorCode::kCorrupt, "profile file holds a different name"};
  return j;
}

std::vector<std::string> TomlProfileStore::list() {
  std::vector<std::string> names;
  auto keys = store_.list(dir_);
  if (!keys) return names;
  for (const auto& k : *keys) {
    auto text = store_.read(k);
    if (!text) continue;
    auto j = profile_from_toml(*text);
    if (j) names.push_back((*j)["name"].get<std::string>());
  }
  std::sort(names.begin(), names.end());
  return names;
}

}  // namespace huysync::config

namespace huysync::config {

Status TomlMemberStore::save(const api::Json& members) {
  if (!members.is_array()) return Error{ErrorCode::kInvalidArgument, "members must be an array"};
  auto t = to_table(api::Json{{"members", members}});
  if (!t) return t.error();
  t->insert_or_assign("schema", kMembersSchema);
  std::ostringstream out;
  out << *t << "\n";
  return store_.write(kKey, out.str());
}

Result<api::Json> TomlMemberStore::load() {
  auto text = store_.read(kKey);
  if (!text) {
    if (text.error().code == ErrorCode::kNotFound) return api::Json::array();
    return text.error();
  }
  toml::parse_result parsed = toml::parse(*text);
  const auto corrupt = [this](const char* why) -> Result<api::Json> {
    (void)store_.quarantine(kKey);
    return Error{ErrorCode::kCorrupt, why};
  };
  if (!parsed) return corrupt("members.toml is not valid TOML");
  api::Json j = from_node(parsed.table());
  if (!j.contains("schema") || !j["schema"].is_number_integer()) return corrupt("members.toml has no schema");
  if (j["schema"].get<int64_t>() != kMembersSchema)
    return Error{ErrorCode::kUnsupported, "members.toml is newer than this build"};
  if (!j.contains("members")) return api::Json::array();
  if (!j["members"].is_array()) return corrupt("members.toml holds no list of members");
  return j["members"];
}

}  // namespace huysync::config
