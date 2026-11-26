#include "http/media_logic.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync::webui;

TEST_CASE("byte ranges as players and TVs ask for them", "[webui][watch]") {
  bool bad = false;
  auto r = parse_range("bytes=0-99", 1000, bad);
  REQUIRE((r && r->first == 0 && r->last == 99 && r->length() == 100));
  r = parse_range("bytes=900-", 1000, bad);
  REQUIRE((r && r->first == 900 && r->last == 999));
  r = parse_range("bytes=-100", 1000, bad);  // the last 100 bytes (MP4 players read the index there)
  REQUIRE((r && r->first == 900 && r->last == 999));
  r = parse_range("bytes=500-5000", 1000, bad);  // past the end: up to the end
  REQUIRE((r && r->last == 999));
  REQUIRE_FALSE(parse_range("bytes=1000-", 1000, bad));
  REQUIRE(bad);                                            // starts past the end: 416
  REQUIRE_FALSE(parse_range("bytes=0-1,5-9", 1000, bad));  // several: the whole file
  REQUIRE_FALSE(bad);
  REQUIRE_FALSE(parse_range("bytes=9-1", 1000, bad));
  REQUIRE_FALSE(parse_range("items=0-1", 1000, bad));
  REQUIRE_FALSE(parse_range("bytes=x-1", 1000, bad));
  REQUIRE_FALSE(parse_range("bytes=99999999999999999999-", 1000, bad));
}

TEST_CASE("a video's type by its extension, and the head TVs need", "[webui][watch]") {
  REQUIRE(media_type("/films/A.MKV") == "video/x-matroska");
  REQUIRE(media_type("a.mp4") == "video/mp4");
  REQUIRE(media_type("a.webm") == "video/webm");
  REQUIRE(media_type("noext") == "application/octet-stream");
  const auto h = media_head(206, "video/mp4", 1000, ByteRange{100, 199});
  REQUIRE(h.starts_with("HTTP/1.1 206 Partial Content\r\n"));
  REQUIRE(h.find("Content-Length: 100\r\n") != std::string::npos);
  REQUIRE(h.find("Content-Range: bytes 100-199/1000\r\n") != std::string::npos);
  REQUIRE(h.find("transferMode.dlna.org: Streaming") != std::string::npos);
  REQUIRE(h.ends_with("\r\n\r\n"));
}
