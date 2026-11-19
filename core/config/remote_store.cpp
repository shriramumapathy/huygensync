#include "huysync/config/remote_store.hpp"

#include <sstream>

#include <toml++/toml.hpp>

namespace huysync::config {

std::vector<api::RemoteDevice> TomlRemoteStore::load() {
  std::vector<api::RemoteDevice> out;
  const auto text = store_.read(kKey);
  if (!text) return out;
  toml::parse_result parsed = toml::parse(*text);
  if (!parsed) {
    (void)store_.quarantine(kKey);
    return out;
  }
  if (const auto* arr = parsed.table()["device"].as_array()) {
    for (const auto& n : *arr) {
      const auto* t = n.as_table();
      if (!t) continue;
      api::RemoteDevice d;
      d.id = (*t)["id"].value_or(std::string());
      d.name = (*t)["name"].value_or(std::string());
      d.token_hash = (*t)["token_sha256"].value_or(std::string());
      d.paired_at = (*t)["paired_at"].value_or(std::int64_t{0});
      out.push_back(std::move(d));  // RemoteAccess checks each before using it
    }
  }
  return out;
}

Status TomlRemoteStore::save(const std::vector<api::RemoteDevice>& devices) {
  toml::array arr;
  for (const auto& d : devices) {
    arr.push_back(toml::table{
        {"id", d.id}, {"name", d.name}, {"token_sha256", d.token_hash}, {"paired_at", d.paired_at}});
  }
  toml::table t{{"schema", 1}, {"device", std::move(arr)}};
  std::ostringstream out;
  out << t << "\n";
  return store_.write(kKey, out.str());
}

}  // namespace huysync::config
