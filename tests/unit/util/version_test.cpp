#include "huysync/util/version.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("version string matches the constants", "[util]") {
  REQUIRE(huysync::util::version() == "0.1.0");
  STATIC_REQUIRE(huysync::util::kVersionMajor == 0);
}
