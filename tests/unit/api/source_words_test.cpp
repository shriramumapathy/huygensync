#include "huysync/api/source_words.hpp"

#include <catch2/catch_test_macros.hpp>

using huysync::api::source_words;

TEST_CASE("a source is called what it is, never its stream's name", "[api][words]") {
  REQUIRE(source_words("") == "Nothing playing");
  REQUIRE(source_words("loopback:Main zone") == "This computer's sound");
  REQUIRE(source_words("capture:HDA Intel PCH: ALC257 Analog") == "Line-in");
  REQUIRE(source_words("network:7481") == "Another computer");
  REQUIRE(source_words("mix of tone loopback:Main zone") == "Several at once");
  REQUIRE(source_words("tone") == "Test tone");
  REQUIRE(source_words("click") == "Clicks");
  REQUIRE(source_words("silence") == "Silence");
  REQUIRE(source_words("song.flac") == "song.flac");  // a file by its own name
  REQUIRE(source_words("huysync.fifo") == "Another program");
}
