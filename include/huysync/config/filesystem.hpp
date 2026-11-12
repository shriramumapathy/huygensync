// FileSystem: the few file operations persistence needs, behind an interface so tests can inject faults
// (a crash between write and rename) and platforms can add durability (fsync) without touching core.
// Thread-safety: implementations are stateless or internally synchronised.
#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/util/result.hpp"

namespace huysync::config {

class FileSystem {
 public:
  virtual ~FileSystem() = default;
  virtual Result<std::string> read(const std::filesystem::path& p) = 0;
  // Creates or truncates `p` and writes `data` completely (and durably, if the implementation can).
  virtual Status write(const std::filesystem::path& p, std::string_view data) = 0;
  // Atomically replaces `to` with `from`.
  virtual Status rename(const std::filesystem::path& from, const std::filesystem::path& to) = 0;
  virtual Status remove(const std::filesystem::path& p) = 0;
  virtual Status create_directories(const std::filesystem::path& p) = 0;
  // Plain file names in `dir` (no subdirectories); empty if `dir` does not exist.
  virtual Result<std::vector<std::string>> list(const std::filesystem::path& dir) = 0;
  virtual bool exists(const std::filesystem::path& p) = 0;
};

// Portable implementation on std::filesystem and fstream. It cannot fsync; see backends/posix for a
// durable one.
std::unique_ptr<FileSystem> make_std_filesystem();

}  // namespace huysync::config
