#include "network_protocol.hpp"

#include <catch2/catch_test_macros.hpp>

#include <random>

using namespace huysync;
using namespace huysync::sources;

namespace {
Token token(std::uint8_t seed) {
  Token t{};
  for (std::size_t i = 0; i < t.size(); ++i) t[i] = static_cast<std::uint8_t>(seed + i);
  return t;
}
}  // namespace

TEST_CASE("tokens round-trip through hex and compare correctly", "[sources]") {
  const Token t = token(7);
  const auto hex = token_to_hex(t);
  REQUIRE(hex.size() == 64);
  REQUIRE(token_from_hex(hex) == t);
  REQUIRE_FALSE(token_from_hex("zz").has_value());
  REQUIRE_FALSE(token_from_hex(std::string(64, 'g')).has_value());
  REQUIRE(token_equal(t, t));
  REQUIRE_FALSE(token_equal(t, token(8)));
}

TEST_CASE("the parser reassembles payload byte-exactly from any fragmentation", "[sources]") {
  const timeline::AudioFormat fmt{SampleRate{44100}, 2, timeline::SampleFormat::kS24};
  std::vector<std::byte> stream = encode_header(fmt, token(1));
  std::vector<std::byte> payload;
  std::mt19937 rng(3);
  for (int b = 0; b < 50; ++b) {
    std::vector<std::byte> block(1 + rng() % 1000);  // not aligned to the 6-byte frame
    for (auto& x : block) x = static_cast<std::byte>(rng());
    payload.insert(payload.end(), block.begin(), block.end());
    const auto enc = encode_block(block);
    stream.insert(stream.end(), enc.begin(), enc.end());
  }
  for (int trial = 0; trial < 20; ++trial) {
    FrameParser p;
    std::vector<std::byte> got;
    std::size_t at = 0;
    while (at < stream.size()) {
      const std::size_t n = std::min<std::size_t>(stream.size() - at, 1 + rng() % (trial == 0 ? 1 : 300));
      REQUIRE(p.feed(std::span<const std::byte>(stream).subspan(at, n), got).ok());
      at += n;
    }
    REQUIRE(p.header().has_value());
    REQUIRE(p.header()->format == fmt);
    REQUIRE(p.header()->token == token(1));
    REQUIRE(got == payload);
  }
}

TEST_CASE("the parser rejects malformed streams", "[sources]") {
  const timeline::AudioFormat fmt{};
  auto h = encode_header(fmt, token(1));
  std::vector<std::byte> out;
  {
    auto bad = h;
    bad[0] = std::byte{'X'};
    FrameParser p;
    REQUIRE_FALSE(p.feed(bad, out).ok());
    REQUIRE(p.failed());
    REQUIRE_FALSE(p.feed(h, out).ok());  // stays failed
  }
  {
    auto bad = h;
    bad[4] = std::byte{9};
    FrameParser p;
    REQUIRE_FALSE(p.feed(bad, out).ok());
  }
  {
    auto bad = h;
    bad[6] = std::byte{0};  // zero channels
    FrameParser p;
    REQUIRE_FALSE(p.feed(bad, out).ok());
  }
  {
    FrameParser p;
    REQUIRE(p.feed(h, out).ok());
    const std::vector<std::byte> huge{std::byte{0xFF}, std::byte{0xFF}, std::byte{0xFF}, std::byte{0x7F}};
    REQUIRE_FALSE(p.feed(huge, out).ok());
  }
  {
    FrameParser p;
    REQUIRE(p.feed(h, out).ok());
    const std::vector<std::byte> zero(4, std::byte{0});
    REQUIRE_FALSE(p.feed(zero, out).ok());
  }
}
