#include "wav.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>

namespace huysync::sources {
namespace {

std::uint32_t u32(std::span<const std::byte> b, std::size_t at) {
  return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8U) |
         (static_cast<std::uint32_t>(b[at + 2]) << 16U) | (static_cast<std::uint32_t>(b[at + 3]) << 24U);
}
std::uint16_t u16(std::span<const std::byte> b, std::size_t at) {
  return static_cast<std::uint16_t>(static_cast<unsigned>(b[at]) | (static_cast<unsigned>(b[at + 1]) << 8U));
}
bool tag(std::span<const std::byte> b, std::size_t at, const char* t) {
  return std::memcmp(b.data() + at, t, 4) == 0;
}
Error corrupt(const char* why) { return Error{ErrorCode::kCorrupt, std::string("WAV: ") + why}; }

}  // namespace

Result<WavLayout> parse_wav_header(std::span<const std::byte> b) {
  if (b.size() < 12 || !tag(b, 0, "RIFF") || !tag(b, 8, "WAVE")) return corrupt("not a RIFF/WAVE file");
  std::size_t at = 12;
  bool have_fmt = false;
  WavLayout out;
  std::uint16_t bits = 0;
  std::uint16_t valid_bits = 0;
  std::uint16_t code = 0;
  std::uint16_t block_align = 0;
  while (at + 8 <= b.size()) {
    const std::uint32_t size = u32(b, at + 4);
    const std::size_t body = at + 8;
    if (tag(b, at, "fmt ")) {
      if (size < 16 || body + size > b.size()) return corrupt("short fmt chunk");
      code = u16(b, body);
      out.format.channels = u16(b, body + 2);
      out.format.rate = SampleRate{u32(b, body + 4)};
      block_align = u16(b, body + 12);
      bits = u16(b, body + 14);
      valid_bits = bits;
      if (code == 0xFFFE) {
        if (size < 40) return corrupt("short extensible fmt chunk");
        valid_bits = u16(b, body + 18);
        code = u16(b, body + 24);  // first two bytes of the sub-format GUID
        static constexpr std::array<unsigned char, 14> kGuidTail{0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80,
                                                                 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
        if (std::memcmp(b.data() + body + 26, kGuidTail.data(), kGuidTail.size()) != 0) {
          return Error{ErrorCode::kUnsupported, "WAV: unknown sub-format"};
        }
      }
      have_fmt = true;
    } else if (tag(b, at, "data")) {
      if (!have_fmt) return corrupt("data before fmt");
      out.data_offset = body;
      out.data_size = size == 0xFFFFFFFFU ? std::numeric_limits<std::uint64_t>::max() : size;
      break;
    }
    if (size > b.size()) {
      if (!tag(b, at, "data")) return corrupt("chunk runs past the header");
    }
    at = body + size + (size & 1U);  // chunks are padded to an even size
  }
  if (!have_fmt) return corrupt("no fmt chunk");
  if (out.data_offset == 0) return corrupt("no data chunk in the first 64 KiB");
  if (code == 1) {
    if (bits == 16 && valid_bits == 16)
      out.format.sample = timeline::SampleFormat::kS16;
    else if (bits == 24 && valid_bits == 24)
      out.format.sample = timeline::SampleFormat::kS24;
    else if (bits == 32)
      out.format.sample = timeline::SampleFormat::kS32;  // 24-in-32 is left-justified
    else
      return Error{ErrorCode::kUnsupported, "WAV: unsupported PCM bit depth"};
  } else if (code == 3 && bits == 32) {
    out.format.sample = timeline::SampleFormat::kF32;
  } else {
    return Error{ErrorCode::kUnsupported, "WAV: only PCM and 32-bit float are supported"};
  }
  if (auto v = timeline::validate(out.format); !v) return v.error();
  if (block_align != out.format.bytes_per_frame())
    return corrupt("block alignment does not match the format");
  return out;
}

Result<std::unique_ptr<WavSource>> WavSource::open(const std::filesystem::path& path) {
  std::unique_ptr<WavSource> s(new WavSource());
  s->file_.open(path, std::ios::binary);
  if (!s->file_) return Error{ErrorCode::kNotFound, "cannot open " + path.string()};
  std::vector<std::byte> head(64 * 1024);
  s->file_.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
  head.resize(static_cast<std::size_t>(s->file_.gcount()));
  auto layout = parse_wav_header(head);
  if (!layout) return layout.error();
  s->file_.clear();
  s->file_.seekg(static_cast<std::streamoff>(layout->data_offset));
  s->remaining_ = layout->data_size;
  s->info_.name = path.filename().string();
  s->info_.format = layout->format;
  s->info_.clock = source::SourceClock::kPulled;
  return s;
}

Result<source::SourceRead> WavSource::read(std::span<std::byte> dst, Duration) {
  source::SourceRead r;
  const auto want = static_cast<std::size_t>(std::min<std::uint64_t>(dst.size(), remaining_));
  file_.read(reinterpret_cast<char*>(dst.data()), static_cast<std::streamsize>(want));
  r.bytes = static_cast<std::size_t>(file_.gcount());
  if (remaining_ != std::numeric_limits<std::uint64_t>::max()) remaining_ -= r.bytes;
  r.end_of_stream = remaining_ == 0 || (r.bytes < want && file_.eof());
  if (file_.bad()) return Error{ErrorCode::kIo, "read error"};
  return r;
}

}  // namespace huysync::sources
