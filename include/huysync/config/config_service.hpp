// FileConfigService: the API's ConfigService on top of a Store ("config.toml").
// Contract: load() reads and validates the file; a missing file means defaults; a corrupt one is
// reported and left in place (defaults are used, nothing is written until a successful set()).
// set() validates the merged result and writes it atomically; on any error nothing changes.
// Thread-safety: internally synchronised.
#pragma once

#include <mutex>

#include "huysync/api/services.hpp"
#include "huysync/config/config.hpp"
#include "huysync/config/store.hpp"

namespace huysync::config {

inline constexpr const char* kConfigKey = "config.toml";

api::Json config_to_json(const Config& c);
Result<Config> config_from_json(const api::Json& j);

class FileConfigService final : public api::ConfigService {
 public:
  explicit FileConfigService(Store& store) : store_(store) {}
  Status load();
  [[nodiscard]] Config current() const;
  api::Json get() override;
  Result<api::Json> set(const api::Json& patch) override;

 private:
  Store& store_;
  mutable std::mutex mutex_;
  Config config_;
};

}  // namespace huysync::config
