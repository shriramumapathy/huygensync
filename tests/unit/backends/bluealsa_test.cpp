#include "bluealsa/bluealsa.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync::backends::bluealsa;

TEST_CASE("BlueALSA raw PCM config is built from validated input only", "[backends]") {
  const auto c = raw_pcm_config("AA:BB:CC:DD:EE:01");
  REQUIRE(c.has_value());
  REQUIRE(c->find("type bluealsa") != std::string::npos);  // the raw type, not the plug-wrapped PCM
  REQUIRE(c->find("device \"AA:BB:CC:DD:EE:01\"") != std::string::npos);
  REQUIRE(c->find("profile \"a2dp\"") != std::string::npos);
  REQUIRE_FALSE(raw_pcm_config("AA:BB:CC:DD:EE:01\" } pcm.evil {").has_value());
  REQUIRE_FALSE(raw_pcm_config("AA:BB:CC:DD:EE:01", "hfp\"").has_value());
  REQUIRE(raw_pcm_config("AA:BB:CC:DD:EE:01", "sco").has_value());
}
