// AudioFormat and sample-format conversion between interleaved integer or float PCM and float32.
// Contract: integer formats are little-endian and interleaved. Conversion to float maps full scale to
// [-1, 1); conversion from float clips to the representable range and rounds to nearest.
// Thread-safety: pure functions. Real-time safe.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "huysync/util/result.hpp"
#include "huysync/util/types.hpp"

namespace huysync::timeline {

enum class SampleFormat : std::uint8_t {
  kS16,      // 16-bit signed, 2 bytes
  kS24,      // 24-bit signed, packed in 3 bytes
  kS24In32,  // 24-bit signed in the low bits of 4 bytes
  kS32,      // 32-bit signed, 4 bytes
  kF32,      // IEEE float, 4 bytes
};

std::string_view to_string(SampleFormat f) noexcept;
std::optional<SampleFormat> sample_format_from_string(std::string_view s) noexcept;

constexpr std::size_t bytes_per_sample(SampleFormat f) noexcept {
  switch (f) {
    case SampleFormat::kS16:
      return 2;
    case SampleFormat::kS24:
      return 3;
    case SampleFormat::kS24In32:
    case SampleFormat::kS32:
    case SampleFormat::kF32:
      return 4;
  }
  return 4;
}

// Significant bits of an integer format; 0 for float.
constexpr int bit_depth(SampleFormat f) noexcept {
  switch (f) {
    case SampleFormat::kS16:
      return 16;
    case SampleFormat::kS24:
    case SampleFormat::kS24In32:
      return 24;
    case SampleFormat::kS32:
      return 32;
    case SampleFormat::kF32:
      return 0;
  }
  return 0;
}

struct AudioFormat {
  SampleRate rate = kInternalRate;
  std::uint32_t channels = kInternalChannels;
  SampleFormat sample = SampleFormat::kF32;

  [[nodiscard]] constexpr std::size_t bytes_per_frame() const noexcept {
    return bytes_per_sample(sample) * channels;
  }
  constexpr bool operator==(const AudioFormat&) const noexcept = default;
};

inline constexpr std::uint32_t kMaxChannels = 8;
inline constexpr std::uint32_t kMinRate = 8000;
inline constexpr std::uint32_t kMaxRate = 384000;

// Validates a format that came from outside the process.
Status validate(const AudioFormat& f);

// Converts whole samples. Returns the number of samples converted: min(in samples, out.size()).
// HUYSYNC_RT
std::size_t to_float(std::span<const std::byte> in, SampleFormat fmt, std::span<float> out) noexcept;
// HUYSYNC_RT
std::size_t from_float(std::span<const float> in, SampleFormat fmt, std::span<std::byte> out) noexcept;

// Interleaved channel conversion into stereo: mono is duplicated, extra channels beyond two are dropped.
// Returns frames written: min(in frames, out.size() / 2).
// HUYSYNC_RT
std::size_t to_stereo(std::span<const float> in, std::uint32_t in_channels, std::span<float> out) noexcept;

}  // namespace huysync::timeline
