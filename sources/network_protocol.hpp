// The network source's wire protocol (replaces v12's open raw-PCM port; finding 2).
//   Header, once, client to server (44 bytes):
//     "HSYN" | version u8 = 1 | sample format u8 | channels u8 | reserved u8 = 0 | rate u32 LE | token[32]
//   Then blocks: length u32 LE (1..65536) | payload (raw PCM in the declared format)
// Block boundaries carry no meaning: payloads are concatenated byte-exactly, and frames are reassembled
// by the ingest worker however the bytes are split (finding 13).
// FrameParser is the pure receiving state machine; it never trusts a length it has not range-checked.
// Thread-safety: value types and a single-threaded parser.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/timeline/audio_format.hpp"
#include "huysync/util/result.hpp"

namespace huysync::sources {

inline constexpr std::size_t kTokenBytes = 32;
inline constexpr std::size_t kHeaderBytes = 44;
inline constexpr std::uint32_t kMaxBlockBytes = 65536;
inline constexpr std::uint8_t kProtocolVersion = 1;

using Token = std::array<std::uint8_t, kTokenBytes>;

std::optional<Token> token_from_hex(std::string_view hex);
std::string token_to_hex(const Token& t);
// Compares in constant time.
bool token_equal(const Token& a, const Token& b) noexcept;

std::uint8_t format_code(timeline::SampleFormat f) noexcept;
std::optional<timeline::SampleFormat> format_from_code(std::uint8_t c) noexcept;

std::vector<std::byte> encode_header(const timeline::AudioFormat& f, const Token& token);
std::vector<std::byte> encode_block(std::span<const std::byte> payload);

class FrameParser {
 public:
  struct Header {
    timeline::AudioFormat format;
    Token token{};
  };
  // Consumes `in`; returns payload bytes found (appended to `payload`). After an error the parser stays
  // failed. The header becomes available once complete.
  Status feed(std::span<const std::byte> in, std::vector<std::byte>& payload);
  [[nodiscard]] const std::optional<Header>& header() const noexcept { return header_; }
  [[nodiscard]] bool failed() const noexcept { return failed_; }

 private:
  std::vector<std::byte> head_;
  std::optional<Header> header_;
  std::array<std::byte, 4> len_buf_{};
  std::size_t len_have_ = 0;
  std::uint32_t block_left_ = 0;
  bool failed_ = false;
};

}  // namespace huysync::sources
