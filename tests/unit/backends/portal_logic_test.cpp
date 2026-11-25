#include "portal_logic.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync::backends::portal;

TEST_CASE("the portal answers on a path made from the bus name and the token", "[portal]") {
  REQUIRE(request_path(":1.42", "huysync3") == "/org/freedesktop/portal/desktop/request/1_42/huysync3");
}

TEST_CASE("a picked file's URI becomes its path", "[portal]") {
  REQUIRE(path_from_uri("file:///home/me/My%20Music/a%26b.flac") == "/home/me/My Music/a&b.flac");
  REQUIRE(path_from_uri("file://localhost/srv/x.wav") == "/srv/x.wav");
  REQUIRE(path_from_uri("file:///caf%C3%A9.ogg") == "/caf\xC3\xA9.ogg");
  REQUIRE_FALSE(path_from_uri("https://example.org/a.mp3"));  // not a local file
  REQUIRE_FALSE(path_from_uri("file://nas/share/a.mp3"));     // a file on another host
  REQUIRE_FALSE(path_from_uri("file:///a%2"));                // a cut-off escape
  REQUIRE_FALSE(path_from_uri("file:///a%zz"));               // not hex
  REQUIRE_FALSE(path_from_uri("file:///a%00b"));              // a NUL
}
