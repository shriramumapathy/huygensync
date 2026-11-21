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
      d.scope = (*t)["scope"].value_or(std::string());  // files from before P20 have none: paired phones
      d.expires_at = (*t)["expires_at"].value_or(std::int64_t{0});
      out.push_back(std::move(d));  // RemoteAccess checks each before using it
    }
  }
  return out;
}

Status TomlRemoteStore::save(const std::vector<api::RemoteDevice>& devices) {
  toml::array arr;
  for (const auto& d : devices) {
    toml::table t{{"id", d.id}, {"name", d.name}, {"token_sha256", d.token_hash}, {"paired_at", d.paired_at}};
    if (!d.scope.empty()) t.insert("scope", d.scope);
    if (d.expires_at != 0) t.insert("expires_at", d.expires_at);
    arr.push_back(std::move(t));
  }
  toml::table t{{"schema", 1}, {"device", std::move(arr)}};
  std::ostringstream out;
  out << t << "\n";
  return store_.write(kKey, out.str());
}

}  // namespace huysync::config
