// TomlProfileStore: group profiles, one TOML file per group under "profiles/" in a Store. Implements the
// API's ProfileStore (JSON in, JSON out); the file format is TOML with a schema number.
// Contract: names are 1..64 printable characters; the file name is derived from the name, and the real
// name is kept inside the file. A corrupt or truncated file is reported as kCorrupt and left untouched.
// Thread-safety: as the underlying Store.
#pragma once

#include "huysync/api/services.hpp"
#include "huysync/config/store.hpp"

namespace huysync::config {

inline constexpr int kProfileSchema = 1;

class TomlProfileStore final : public api::ProfileStore {
 public:
  // `dir`: where in the store the files go; scenes use another directory than profiles.
  explicit TomlProfileStore(Store& store, std::string dir = "profiles")
      : store_(store), dir_(std::move(dir)) {}
  Status save(const std::string& name, const api::Json& profile) override;
  Result<api::Json> load(const std::string& name) override;
  std::vector<std::string> list() override;

  static std::string file_key(std::string_view name, std::string_view dir = "profiles");

 private:
  Store& store_;
  std::string dir_;
};

// TomlMemberStore: the outputs the group has had, with their settings, in one file "members.toml" in a
// Store. A corrupt file is moved aside (Store::quarantine) and the group starts with no history.
inline constexpr int kMembersSchema = 1;

class TomlMemberStore final : public api::MemberStore {
 public:
  static constexpr const char* kKey = "members.toml";
  explicit TomlMemberStore(Store& store) : store_(store) {}
  Result<api::Json> load() override;
  Status save(const api::Json& members) override;

 private:
  Store& store_;
};

// Conversion used by the store; exposed for tests.
Result<std::string> profile_to_toml(const api::Json& profile);
Result<api::Json> profile_from_toml(std::string_view text);

}  // namespace huysync::config
