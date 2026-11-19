// TomlRemoteStore: the phone remote's paired devices ("remotes.toml" in the state Store): an id, a name,
// when, and a SHA-256 digest of the device's token (never the token). A damaged file is moved aside and
// no device is paired. Thread-safety: as the Store.
#pragma once

#include "huysync/api/remote_access.hpp"
#include "huysync/config/store.hpp"

namespace huysync::config {

class TomlRemoteStore final : public api::RemoteStore {
 public:
  static constexpr const char* kKey = "remotes.toml";
  explicit TomlRemoteStore(Store& store) : store_(store) {}
  std::vector<api::RemoteDevice> load() override;
  Status save(const std::vector<api::RemoteDevice>& devices) override;

 private:
  Store& store_;
};

}  // namespace huysync::config
