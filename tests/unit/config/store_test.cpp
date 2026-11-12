#include "huysync/config/store.hpp"

#include <catch2/catch_test_macros.hpp>

#include <fstream>

#include "support/temp_dir.hpp"

using namespace huysync;
using namespace huysync::config;

namespace {

// Wraps the real filesystem and fails the next rename: a crash between write and rename.
class CrashingFs final : public FileSystem {
 public:
  explicit CrashingFs(FileSystem& real) : real_(real) {}
  Result<std::string> read(const std::filesystem::path& p) override { return real_.read(p); }
  Status write(const std::filesystem::path& p, std::string_view d) override {
    if (fail_write) return Error{ErrorCode::kIo, "disk full"};
    return real_.write(p, d);
  }
  Status rename(const std::filesystem::path& f, const std::filesystem::path& t) override {
    if (crash_on_rename) {
      crash_on_rename = false;
      leftovers.push_back(f);
      return Error{ErrorCode::kIo, "process killed"};
    }
    return real_.rename(f, t);
  }
  // A real crash would not clean up its temporary file: suppress removal of it.
  Status remove(const std::filesystem::path& p) override {
    for (const auto& l : leftovers) {
      if (l == p) return ok_status();
    }
    return real_.remove(p);
  }
  Status create_directories(const std::filesystem::path& p) override { return real_.create_directories(p); }
  Result<std::vector<std::string>> list(const std::filesystem::path& d) override { return real_.list(d); }
  bool exists(const std::filesystem::path& p) override { return real_.exists(p); }
  bool crash_on_rename = false;
  bool fail_write = false;
  std::vector<std::filesystem::path> leftovers;

 private:
  FileSystem& real_;
};

}  // namespace

TEST_CASE("FileStore round-trips documents", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  REQUIRE(store.write("a.toml", "x = 1\n").ok());
  REQUIRE(*store.read("a.toml") == "x = 1\n");
  REQUIRE(store.write("profiles/p.toml", "y").ok());
  REQUIRE(*store.list("profiles") == std::vector<std::string>{"profiles/p.toml"});
  REQUIRE(store.read("missing").error().code == ErrorCode::kNotFound);
  REQUIRE(store.remove("a.toml").ok());
  REQUIRE(store.read("a.toml").error().code == ErrorCode::kNotFound);
}

TEST_CASE("FileStore keys cannot escape the root", "[config]") {
  for (const char* bad :
       {"../x", "/etc/passwd", "a/b/c", ".hidden", "", "a/../b", "x y", "a\\b", "p.toml.tmp-3"}) {
    INFO(bad);
    REQUIRE_FALSE(is_valid_key(bad));
  }
  REQUIRE(is_valid_key("profiles/Living_room-1234abcd.toml"));
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  REQUIRE(store.write("../evil", "x").error().code == ErrorCode::kInvalidArgument);
}

TEST_CASE("a crash between write and rename leaves the old file intact", "[config]") {
  test::TempDir dir;
  auto real = make_std_filesystem();
  CrashingFs fs(*real);
  {
    FileStore store(fs, dir.path());
    REQUIRE(store.write("config.toml", "old").ok());
    fs.crash_on_rename = true;
    REQUIRE_FALSE(store.write("config.toml", "new and longer").ok());
    REQUIRE(*store.read("config.toml") == "old");
    REQUIRE(fs.leftovers.size() == 1);
    REQUIRE(real->exists(fs.leftovers[0]));  // the half-finished temporary is still there
    fs.fail_write = true;
    REQUIRE_FALSE(store.write("config.toml", "x").ok());
    REQUIRE(*store.read("config.toml") == "old");
  }
  // Restart: the leftover temporary is swept, the document is the old one.
  fs.leftovers.clear();
  fs.fail_write = false;
  FileStore restarted(fs, dir.path());
  REQUIRE(*real->list(dir.path()) == std::vector<std::string>{"config.toml"});
  REQUIRE(*restarted.read("config.toml") == "old");
}

TEST_CASE("quarantine keeps a corrupt document aside", "[config]") {
  test::TempDir dir;
  auto fs = make_std_filesystem();
  FileStore store(*fs, dir.path());
  REQUIRE(store.write("devices.json", "{broken").ok());
  REQUIRE(store.quarantine("devices.json").ok());
  REQUIRE(store.read("devices.json").error().code == ErrorCode::kNotFound);
  REQUIRE(*fs->read(dir.path() / "devices.json.corrupt") == "{broken");
  REQUIRE(store.list("")->empty());
}
