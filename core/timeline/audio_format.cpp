#include "huysync/timeline/audio_format.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace huysync::timeline {
namespace {

std::int32_t read_le(const std::byte* p, std::size_t n) noexcept {
  std::uint32_t u = 0;
  for (std::size_t i = 0; i < n; ++i) u |= static_cast<std::uint32_t>(p[i]) << (8U * i);
  // Sign-extend from n*8 bits.
  const unsigned shift = static_cast<unsigned>(32 - 8 * n);
  return static_cast<std::int32_t>(u << shift) >> shift;
}

void write_le(std::byte* p, std::int32_t v, std::size_t n) noexcept {
  const auto u = static_cast<std::uint32_t>(v);
  for (std::size_t i = 0; i < n; ++i) p[i] = static_cast<std::byte>((u >> (8U * i)) & 0xFFU);
}

std::int32_t quantise(float x, int bits) noexcept {
  const double scale = std::ldexp(1.0, bits - 1);
  const double max = scale - 1.0;
  double v = static_cast<double>(x) * scale;
  if (!(v == v)) v = 0.0;  // NaN becomes silence
  v = std::clamp(std::nearbyint(v), -scale, max);
  return static_cast<std::int32_t>(v);
}

}  // namespace

std::string_view to_string(SampleFormat f) noexcept {
  switch (f) {
    case SampleFormat::kS16:
      return "s16";
    case SampleFormat::kS24:
      return "s24";
    case SampleFormat::kS24In32:
      return "s24_32";
    case SampleFormat::kS32:
      return "s32";
    case SampleFormat::kF32:
      return "f32";
  }
  return "unknown";
}

std::optional<SampleFormat> sample_format_from_string(std::string_view s) noexcept {
  for (auto f : {SampleFormat::kS16, SampleFormat::kS24, SampleFormat::kS24In32, SampleFormat::kS32,
                 SampleFormat::kF32}) {
    if (to_string(f) == s) return f;
  }
  return std::nullopt;
}

Status validate(const AudioFormat& f) {
  if (f.channels == 0 || f.channels > kMaxChannels) {
    return Error{ErrorCode::kOutOfRange, "channels must be 1.." + std::to_string(kMaxChannels)};
  }
  if (f.rate.hz() < kMinRate || f.rate.hz() > kMaxRate) {
    return Error{ErrorCode::kOutOfRange,
                 "rate must be " + std::to_string(kMinRate) + ".." + std::to_string(kMaxRate)};
  }
  return ok_status();
}

std::size_t to_float(std::span<const std::byte> in, SampleFormat fmt, std::span<float> out) noexcept {
  const std::size_t bps = bytes_per_sample(fmt);
  const std::size_t n = std::min(in.size() / bps, out.size());
  const std::byte* p = in.data();
  for (std::size_t i = 0; i < n; ++i, p += bps) {
    switch (fmt) {
      case SampleFormat::kS16:
        out[i] = static_cast<float>(read_le(p, 2)) / 32768.0F;
        break;
      case SampleFormat::kS24:
        out[i] = static_cast<float>(read_le(p, 3)) / 8388608.0F;
        break;
      case SampleFormat::kS24In32:
        out[i] = static_cast<float>(read_le(p, 3)) / 8388608.0F;
        break;
      case SampleFormat::kS32:
        out[i] = static_cast<float>(static_cast<double>(read_le(p, 4)) / 2147483648.0);
        break;
      case SampleFormat::kF32: {
        float f = 0.0F;
        std::memcpy(&f, p, 4);
        out[i] = std::isfinite(f) ? f : 0.0F;
        break;
      }
    }
  }
  return n;
}

std::size_t from_float(std::span<const float> in, SampleFormat fmt, std::span<std::byte> out) noexcept {
  const std::size_t bps = bytes_per_sample(fmt);
  const std::size_t n = std::min(in.size(), out.size() / bps);
  std::byte* p = out.data();
  for (std::size_t i = 0; i < n; ++i, p += bps) {
    switch (fmt) {
      case SampleFormat::kS16:
        write_le(p, quantise(in[i], 16), 2);
        break;
      case SampleFormat::kS24:
        write_le(p, quantise(in[i], 24), 3);
        break;
      case SampleFormat::kS24In32:
        write_le(p, quantise(in[i], 24), 4);
        break;
      case SampleFormat::kS32:
        write_le(p, quantise(in[i], 32), 4);
        break;
      case SampleFormat::kF32: {
        const float f = std::isfinite(in[i]) ? std::clamp(in[i], -1.0F, 1.0F) : 0.0F;
        std::memcpy(p, &f, 4);
        break;
      }
    }
  }
  return n;
}

std::size_t to_stereo(std::span<const float> in, std::uint32_t in_channels, std::span<float> out) noexcept {
  if (in_channels == 0) return 0;
  const std::size_t frames = std::min(in.size() / in_channels, out.size() / 2);
  for (std::size_t f = 0; f < frames; ++f) {
    const float l = in[f * in_channels];
    const float r = in_channels >= 2 ? in[f * in_channels + 1] : l;
    out[2 * f] = l;
    out[2 * f + 1] = r;
  }
  return frames;
}

}  // namespace huysync::timeline
