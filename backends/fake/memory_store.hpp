// MemoryStore: a config::Store kept in memory, with write failures on demand. Used by tests, and by the
// daemon's simulated backend so that a simulated takeover never leaves a record on disk.
// Thread-safety: none; one user at a time.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "huysync/config/store.hpp"

namespace huysync::backends::fake {

class MemoryStore final : public config::Store {
 public:
  Result<std::string> read(const std::string& key) override {
    const auto it = docs.find(key);
    if (it == docs.end()) return Error{ErrorCode::kNotFound, "no such document"};
    return it->second;
  }
  Status write(const std::string& key, std::string_view contents) override {
    if (fail_writes) return Error{ErrorCode::kIo, "disk full"};
    docs[key] = std::string(contents);
    return {};
  }
  Status remove(const std::string& key) override {
    if (fail_writes) return Error{ErrorCode::kIo, "disk full"};
    if (docs.erase(key) == 0) return Error{ErrorCode::kNotFound, "no such document"};
    return {};
  }
  Result<std::vector<std::string>> list(const std::string&) override {
    std::vector<std::string> v;
    for (const auto& [k, d] : docs) v.push_back(k);
    return v;
  }
  Status quarantine(const std::string& key) override {
    const auto it = docs.find(key);
    if (it == docs.end()) return Error{ErrorCode::kNotFound, "no such document"};
    docs[key + ".corrupt"] = it->second;
    docs.erase(it);
    return {};
  }

  std::map<std::string, std::string> docs;
  bool fail_writes = false;
};

}  // namespace huysync::backends::fake
