// TempDir: a fresh private directory under the system temp dir, removed on destruction.
#pragma once

#include <cstdlib>
#include <filesystem>
#include <string>

namespace huysync::test {

class TempDir {
 public:
  TempDir() {
    static int counter = 0;  // NOLINT: test helper, single-threaded use
    const auto base = std::filesystem::temp_directory_path();
    for (;;) {
      path_ =
          base / ("huysync-test-" + std::to_string(std::rand()) + "-" + std::to_string(++counter));  // NOLINT
      std::error_code ec;
      if (std::filesystem::create_directory(path_, ec)) break;
    }
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
  [[nodiscard]] const std::filesystem::path& path() const { return path_; }

 private:
  std::filesystem::path path_;
};

}  // namespace huysync::test
