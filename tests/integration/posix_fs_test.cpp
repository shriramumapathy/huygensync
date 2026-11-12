#include <catch2/catch_test_macros.hpp>

#include <sys/stat.h>

#include "huysync/config/store.hpp"

#include "posix/posix_filesystem.hpp"
#include "support/temp_dir.hpp"

using namespace huysync;

TEST_CASE("PosixFileSystem writes private files through the atomic store", "[config][integration]") {
  test::TempDir dir;
  auto fs = backends::posix::make_posix_filesystem();
  config::FileStore store(*fs, dir.path() / "state");
  REQUIRE(store.write("devices.json", "{}").ok());
  REQUIRE(store.write("devices.json", R"({"schema":1,"devices":{}})").ok());
  REQUIRE(*store.read("devices.json") == R"({"schema":1,"devices":{}})");
  struct stat st{};
  REQUIRE(::stat((dir.path() / "state" / "devices.json").c_str(), &st) == 0);
  REQUIRE((st.st_mode & 0777) == 0600);
  REQUIRE(::stat((dir.path() / "state").c_str(), &st) == 0);
  REQUIRE((st.st_mode & 0777) == 0700);
}
