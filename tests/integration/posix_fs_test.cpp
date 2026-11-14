#include <catch2/catch_test_macros.hpp>

#include <sys/stat.h>

#include "huysync/config/store.hpp"

#include "posix/instance_lock.hpp"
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

TEST_CASE("instance_01_only_one_holder_per_state_directory_and_the_lock_goes_with_its_holder",
          "[config][integration]") {
  test::TempDir dir;
  {
    auto first = backends::posix::InstanceLock::acquire(dir.path());
    REQUIRE(first.ok());
    const auto second = backends::posix::InstanceLock::acquire(dir.path());
    REQUIRE_FALSE(second.ok());
    REQUIRE(second.error().code == ErrorCode::kAlreadyExists);
    REQUIRE(second.error().message.find("another huysyncd") != std::string::npos);
  }
  REQUIRE(backends::posix::InstanceLock::acquire(dir.path()).ok());
  REQUIRE(backends::posix::InstanceLock::acquire(dir.path() / "missing").error().code == ErrorCode::kIo);
}
