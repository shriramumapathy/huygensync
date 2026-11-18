#include "huysync/config/zone_store.hpp"

#include <sstream>

#include <toml++/toml.hpp>

namespace huysync::config {

std::vector<std::string> TomlZoneStore::load() {
  std::vector<std::string> names;
  const auto text = store_.read(kKey);
  if (!text) return names;
  toml::parse_result parsed = toml::parse(*text);
  if (!parsed) {
    (void)store_.quarantine(kKey);
    return names;
  }
  if (const auto* arr = parsed.table()["names"].as_array()) {
    for (const auto& n : *arr) {
      if (const auto s = n.value<std::string>()) names.push_back(*s);
    }
  }
  return names;  // the server checks each name before using it
}

Status TomlZoneStore::save(const std::vector<std::string>& names) {
  toml::array arr;
  for (const auto& n : names) arr.push_back(n);
  toml::table t{{"schema", 1}, {"names", std::move(arr)}};
  std::ostringstream out;
  out << t << "\n";
  return store_.write(kKey, out.str());
}

}  // namespace huysync::config
