// WAV parsing and the WAV file source.
// parse_wav_header() is pure and strict: RIFF/WAVE, a fmt chunk of PCM (1), IEEE float (3) or
// EXTENSIBLE (0xFFFE with a PCM or float sub-format), 1..8 channels, 8 kHz..384 kHz, sizes that agree,
// chunks padded to even sizes, unknown chunks skipped. A data size of 0xFFFFFFFF (streamed WAV) means
// "until end of file". Anything else is rejected with kCorrupt or kUnsupported.
// WavSource: a pulled AudioSource that delivers the data chunk's bytes as-is.
// Thread-safety: WavSource is read by the ingest thread only.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>

#include "huysync/source/audio_source.hpp"

namespace huysync::sources {

struct WavLayout {
  timeline::AudioFormat format;
  std::uint64_t data_offset = 0;
  std::uint64_t data_size = 0;  // UINT64_MAX: until end of file
};

// `head` holds at least the start of the file up to the data chunk header (64 KiB is plenty).
Result<WavLayout> parse_wav_header(std::span<const std::byte> head);

class WavSource final : public source::AudioSource {
 public:
  static Result<std::unique_ptr<WavSource>> open(const std::filesystem::path& path);
  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;

 private:
  WavSource() = default;
  std::ifstream file_;
  source::SourceInfo info_;
  std::uint64_t remaining_ = 0;
};

}  // namespace huysync::sources
