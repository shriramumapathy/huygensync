// TomlZoneStore: the names of the zones besides "main" ("zones.toml" in the state Store), so they come
// back after a restart. A damaged file is moved aside and the daemon starts with main only.
// Thread-safety: as the Store.
#pragma once

#include "huysync/api/services.hpp"
#include "huysync/config/store.hpp"

namespace huysync::config {

class TomlZoneStore final : public api::ZoneStore {
 public:
  static constexpr const char* kKey = "zones.toml";
  explicit TomlZoneStore(Store& store) : store_(store) {}
  std::vector<std::string> load() override;
  Status save(const std::vector<std::string>& names) override;

 private:
  Store& store_;
};

}  // namespace huysync::config
