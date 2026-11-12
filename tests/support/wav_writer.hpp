// Writes WAV fixtures for tests: PCM or float, optional EXTENSIBLE header, optional extra chunks.
#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace huysync::test {

struct WavSpec {
  std::uint16_t code = 1;  // 1 PCM, 3 float
  std::uint16_t channels = 2;
  std::uint32_t rate = 48000;
  std::uint16_t bits = 16;
  std::uint16_t valid_bits = 0;  // 0: same as bits
  bool extensible = false;
  bool odd_list_chunk = false;
  bool streamed_size = false;  // data size 0xFFFFFFFF
};

inline void put16(std::string& s, std::uint16_t v) {
  s.push_back(static_cast<char>(v & 0xFF));
  s.push_back(static_cast<char>(v >> 8));
}
inline void put32(std::string& s, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) s.push_back(static_cast<char>((v >> (8 * i)) & 0xFF));
}

inline std::string wav_bytes(const WavSpec& w, const std::string& data) {
  std::string fmt;
  const std::uint16_t block = static_cast<std::uint16_t>(w.channels * w.bits / 8);
  put16(fmt, w.extensible ? 0xFFFE : w.code);
  put16(fmt, w.channels);
  put32(fmt, w.rate);
  put32(fmt, w.rate * block);
  put16(fmt, block);
  put16(fmt, w.bits);
  if (w.extensible) {
    put16(fmt, 22);
    put16(fmt, w.valid_bits != 0 ? w.valid_bits : w.bits);
    put32(fmt, 3);  // channel mask
    put16(fmt, w.code);
    const unsigned char tail[14] = {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80,
                                    0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
    fmt.append(reinterpret_cast<const char*>(tail), 14);
  }
  std::string body = "WAVE";
  body += "fmt ";
  put32(body, static_cast<std::uint32_t>(fmt.size()));
  body += fmt;
  if (w.odd_list_chunk) {
    body += "LIST";
    put32(body, 5);
    body += "abcde";
    body.push_back('\0');  // pad byte
  }
  body += "data";
  put32(body, w.streamed_size ? 0xFFFFFFFFU : static_cast<std::uint32_t>(data.size()));
  body += data;
  std::string out = "RIFF";
  put32(out, static_cast<std::uint32_t>(body.size()));
  return out + body;
}

inline void write_file(const std::filesystem::path& p, const std::string& bytes) {
  std::ofstream f(p, std::ios::binary);
  f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

}  // namespace huysync::test
