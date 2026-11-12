// Store and FileStore: named documents under one root directory, written atomically.
// Contract: write() goes to a temporary file in the same directory and is renamed into place, so a crash
// leaves either the old or the new document, never a half-written one. Keys are relative paths of at most
// two components of [A-Za-z0-9._-] (no "..", no leading dot): user input can never escape the root.
// Thread-safety: FileStore serialises its own operations. Not real-time safe.
#pragma once

#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

#include "huysync/config/filesystem.hpp"

namespace huysync::config {

class Store {
 public:
  virtual ~Store() = default;
  virtual Result<std::string> read(const std::string& key) = 0;
  virtual Status write(const std::string& key, std::string_view contents) = 0;
  virtual Status remove(const std::string& key) = 0;
  // Keys directly under `dir` ("" for the root), sorted.
  virtual Result<std::vector<std::string>> list(const std::string& dir) = 0;
  // Moves a bad document aside as <key>.corrupt so it is kept for inspection and not overwritten.
  virtual Status quarantine(const std::string& key) = 0;
};

bool is_valid_key(std::string_view key) noexcept;

class FileStore final : public Store {
 public:
  // Removes temporary files a crash may have left behind.
  FileStore(FileSystem& fs, std::filesystem::path root);

  Result<std::string> read(const std::string& key) override;
  Status write(const std::string& key, std::string_view contents) override;
  Status remove(const std::string& key) override;
  Result<std::vector<std::string>> list(const std::string& dir) override;
  Status quarantine(const std::string& key) override;
  [[nodiscard]] const std::filesystem::path& root() const noexcept { return root_; }

 private:
  void sweep_temporaries(const std::filesystem::path& dir);
  FileSystem& fs_;
  std::filesystem::path root_;
  std::mutex mutex_;
  std::uint64_t counter_ = 0;
};

}  // namespace huysync::config
