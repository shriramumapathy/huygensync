// DbusValue: a plain tree of D-Bus values. The sd-bus adapter converts messages into it; everything that
// interprets BlueZ data works on this tree, so it can be tested with recorded payloads and no bus.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace huysync::backends::bluez {

struct DbusValue;
using DbusArray = std::vector<DbusValue>;
using DbusDict = std::map<std::string, DbusValue>;  // a{sv}, a{oa{sa{sv}}} keyed by string or path

struct ObjectPath {
  std::string path;
  bool operator==(const ObjectPath&) const = default;
};

struct DbusValue {
  std::variant<std::monostate, bool, std::int64_t, std::uint64_t, double, std::string, ObjectPath,
               std::shared_ptr<DbusArray>, std::shared_ptr<DbusDict>>
      v;

  DbusValue() = default;
  DbusValue(bool b) : v(b) {}                      // NOLINT: literal construction in tests
  DbusValue(std::int64_t i) : v(i) {}              // NOLINT
  DbusValue(std::uint64_t u) : v(u) {}             // NOLINT
  DbusValue(double d) : v(d) {}                    // NOLINT
  DbusValue(std::string s) : v(std::move(s)) {}    // NOLINT
  DbusValue(const char* s) : v(std::string(s)) {}  // NOLINT
  DbusValue(ObjectPath p) : v(std::move(p)) {}     // NOLINT
  DbusValue(DbusArray a) : v(std::make_shared<DbusArray>(std::move(a))) {}  // NOLINT
  DbusValue(DbusDict d) : v(std::make_shared<DbusDict>(std::move(d))) {}    // NOLINT

  [[nodiscard]] const DbusDict* dict() const {
    const auto* p = std::get_if<std::shared_ptr<DbusDict>>(&v);
    return p ? p->get() : nullptr;
  }
  [[nodiscard]] const DbusArray* array() const {
    const auto* p = std::get_if<std::shared_ptr<DbusArray>>(&v);
    return p ? p->get() : nullptr;
  }
  [[nodiscard]] const std::string* str() const { return std::get_if<std::string>(&v); }
  [[nodiscard]] const ObjectPath* path() const { return std::get_if<ObjectPath>(&v); }
  [[nodiscard]] const bool* boolean() const { return std::get_if<bool>(&v); }
  // Any integer type, widened.
  [[nodiscard]] bool integer(std::int64_t& out) const {
    if (const auto* i = std::get_if<std::int64_t>(&v)) {
      out = *i;
      return true;
    }
    if (const auto* u = std::get_if<std::uint64_t>(&v); u && *u <= static_cast<std::uint64_t>(INT64_MAX)) {
      out = static_cast<std::int64_t>(*u);
      return true;
    }
    return false;
  }
};

}  // namespace huysync::backends::bluez
