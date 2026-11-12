#include "network_protocol.hpp"

#include <cstring>

namespace huysync::sources {

std::optional<Token> token_from_hex(std::string_view hex) {
  if (hex.size() != 2 * kTokenBytes) return std::nullopt;
  Token t{};
  auto nib = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (std::size_t i = 0; i < kTokenBytes; ++i) {
    const int hi = nib(hex[2 * i]);
    const int lo = nib(hex[2 * i + 1]);
    if (hi < 0 || lo < 0) return std::nullopt;
    t[i] = static_cast<std::uint8_t>(hi * 16 + lo);
  }
  return t;
}

std::string token_to_hex(const Token& t) {
  static constexpr char kHex[] = "0123456789abcdef";
  std::string s;
  for (auto b : t) {
    s.push_back(kHex[b >> 4U]);
    s.push_back(kHex[b & 0xFU]);
  }
  return s;
}

bool token_equal(const Token& a, const Token& b) noexcept {
  std::uint8_t diff = 0;
  for (std::size_t i = 0; i < kTokenBytes; ++i) diff = static_cast<std::uint8_t>(diff | (a[i] ^ b[i]));
  return diff == 0;
}

std::uint8_t format_code(timeline::SampleFormat f) noexcept { return static_cast<std::uint8_t>(f); }

std::optional<timeline::SampleFormat> format_from_code(std::uint8_t c) noexcept {
  if (c > static_cast<std::uint8_t>(timeline::SampleFormat::kF32)) return std::nullopt;
  return static_cast<timeline::SampleFormat>(c);
}

std::vector<std::byte> encode_header(const timeline::AudioFormat& f, const Token& token) {
  std::vector<std::byte> h(kHeaderBytes);
  std::memcpy(h.data(), "HSYN", 4);
  h[4] = std::byte{kProtocolVersion};
  h[5] = std::byte{format_code(f.sample)};
  h[6] = static_cast<std::byte>(f.channels);
  h[7] = std::byte{0};
  for (int i = 0; i < 4; ++i)
    h[8 + static_cast<std::size_t>(i)] = static_cast<std::byte>((f.rate.hz() >> (8 * i)) & 0xFFU);
  std::memcpy(h.data() + 12, token.data(), kTokenBytes);
  return h;
}

std::vector<std::byte> encode_block(std::span<const std::byte> payload) {
  std::vector<std::byte> b(4 + payload.size());
  const auto n = static_cast<std::uint32_t>(payload.size());
  for (int i = 0; i < 4; ++i) b[static_cast<std::size_t>(i)] = static_cast<std::byte>((n >> (8 * i)) & 0xFFU);
  if (!payload.empty()) std::memcpy(b.data() + 4, payload.data(), payload.size());
  return b;
}

Status FrameParser::feed(std::span<const std::byte> in, std::vector<std::byte>& payload) {
  if (failed_) return Error{ErrorCode::kParse, "stream already failed"};
  auto fail = [&](const char* why) -> Status {
    failed_ = true;
    return Error{ErrorCode::kParse, why};
  };
  while (!in.empty()) {
    if (!header_) {
      const std::size_t take = std::min(in.size(), kHeaderBytes - head_.size());
      head_.insert(head_.end(), in.begin(), in.begin() + static_cast<std::ptrdiff_t>(take));
      in = in.subspan(take);
      if (head_.size() < kHeaderBytes) continue;
      if (std::memcmp(head_.data(), "HSYN", 4) != 0) return fail("bad magic");
      if (head_[4] != std::byte{kProtocolVersion}) return fail("unsupported protocol version");
      const auto fmt = format_from_code(static_cast<std::uint8_t>(head_[5]));
      if (!fmt) return fail("unknown sample format");
      Header h;
      h.format.sample = *fmt;
      h.format.channels = static_cast<std::uint32_t>(head_[6]);
      std::uint32_t rate = 0;
      for (int i = 0; i < 4; ++i)
        rate |= static_cast<std::uint32_t>(head_[8 + static_cast<std::size_t>(i)]) << (8 * i);
      h.format.rate = SampleRate{rate};
      if (!timeline::validate(h.format)) return fail("invalid format in header");
      std::memcpy(h.token.data(), head_.data() + 12, kTokenBytes);
      header_ = h;
      continue;
    }
    if (block_left_ == 0) {
      while (len_have_ < 4 && !in.empty()) {
        len_buf_[len_have_++] = in.front();
        in = in.subspan(1);
      }
      if (len_have_ < 4) break;
      std::uint32_t n = 0;
      for (int i = 0; i < 4; ++i)
        n |= static_cast<std::uint32_t>(len_buf_[static_cast<std::size_t>(i)]) << (8 * i);
      len_have_ = 0;
      if (n == 0 || n > kMaxBlockBytes) return fail("block length out of range");
      block_left_ = n;
    }
    const std::size_t take = std::min<std::size_t>(in.size(), block_left_);
    payload.insert(payload.end(), in.begin(), in.begin() + static_cast<std::ptrdiff_t>(take));
    in = in.subspan(take);
    block_left_ -= static_cast<std::uint32_t>(take);
  }
  return ok_status();
}

}  // namespace huysync::sources
