#include "polyphase_resampler.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace huysync::dsp {

std::string_view to_string(ResamplerQuality q) noexcept {
  switch (q) {
    case ResamplerQuality::kFast:
      return "fast";
    case ResamplerQuality::kBalanced:
      return "balanced";
    case ResamplerQuality::kBest:
      return "best";
  }
  return "balanced";
}

std::optional<ResamplerQuality> resampler_quality_from_string(std::string_view s) noexcept {
  for (auto q : {ResamplerQuality::kFast, ResamplerQuality::kBalanced, ResamplerQuality::kBest}) {
    if (to_string(q) == s) return q;
  }
  return std::nullopt;
}

std::unique_ptr<Resampler> make_resampler(ResamplerQuality quality, std::uint32_t channels,
                                          double nominal_ratio, std::size_t max_block) {
  const double down = nominal_ratio > 1.0 ? 1.0 / nominal_ratio : 1.0;
  switch (quality) {
    case ResamplerQuality::kFast:
      return std::make_unique<detail::CubicResampler>(channels, max_block);
    case ResamplerQuality::kBest:
      return std::make_unique<detail::SincResampler>(channels, 64, 0.5 * down * 0.92, 10.0, 2048, max_block);
    case ResamplerQuality::kBalanced:
      break;
  }
  return std::make_unique<detail::SincResampler>(channels, 32, 0.5 * down * 0.86, 8.0, 1024, max_block);
}

namespace detail {

BufferedResampler::BufferedResampler(std::uint32_t channels, std::size_t half_taps, std::size_t max_block)
    : channels_(channels == 0 ? 1 : channels),
      half_(half_taps),
      max_block_(std::max<std::size_t>(max_block, 1)),
      capacity_(max_block_ + 2 * half_taps + 8),
      buf_(capacity_ * channels_, 0.0F) {}

void BufferedResampler::set_ratio(double ratio) noexcept {
  ratio_ = std::isfinite(ratio) ? std::clamp(ratio, kMinRatio, kMaxRatio) : 1.0;
}

void BufferedResampler::reset(double initial_position) noexcept {
  buf_start_ = 0;
  fed_ = 0;
  pos_ = std::max(initial_position, static_cast<double>(half_) - 1.0);
}

std::size_t BufferedResampler::input_needed(std::size_t out_frames) const noexcept {
  if (out_frames == 0) return 0;
  const double last = pos_ + static_cast<double>(out_frames - 1) * ratio_;
  const auto need_end = static_cast<std::int64_t>(std::floor(last)) + static_cast<std::int64_t>(half_) + 1;
  return need_end > fed_ ? static_cast<std::size_t>(need_end - fed_) : 0;
}

ResampleResult BufferedResampler::process(std::span<const float> in, std::span<float> out) noexcept {
  ResampleResult r;
  // 1. Append input.
  const std::size_t held = static_cast<std::size_t>(fed_ - buf_start_);
  const std::size_t space = capacity_ - held;
  r.consumed = std::min({in.size() / channels_, space, max_block_});
  if (r.consumed > 0) std::memcpy(&buf_[held * channels_], in.data(), r.consumed * channels_ * sizeof(float));
  fed_ += static_cast<std::int64_t>(r.consumed);

  // 2. Produce while the filter has every tap it needs.
  const std::size_t out_frames = out.size() / channels_;
  const auto half = static_cast<std::int64_t>(half_);
  while (r.produced < out_frames) {
    const double fl = std::floor(pos_);
    const auto ip = static_cast<std::int64_t>(fl);
    if (ip + half >= fed_) break;
    const std::int64_t first = ip - half + 1;
    if (first < buf_start_) {  // history missing (only possible right after reset): treat as silence
      std::fill_n(&out[r.produced * channels_], channels_, 0.0F);
    } else {
      interpolate(&buf_[static_cast<std::size_t>(first - buf_start_) * channels_], pos_ - fl,
                  &out[r.produced * channels_]);
    }
    pos_ += ratio_;
    ++r.produced;
  }

  // 3. Drop input the next output frame can no longer reach.
  const std::int64_t keep_from = std::max(buf_start_, static_cast<std::int64_t>(std::floor(pos_)) - half + 1);
  const std::int64_t drop = std::min(keep_from, fed_) - buf_start_;
  if (drop > 0) {
    const auto remaining = static_cast<std::size_t>(fed_ - buf_start_ - drop);
    std::memmove(buf_.data(), &buf_[static_cast<std::size_t>(drop) * channels_],
                 remaining * channels_ * sizeof(float));
    buf_start_ += drop;
  }
  return r;
}

CubicResampler::CubicResampler(std::uint32_t channels, std::size_t max_block)
    : BufferedResampler(channels, 2, max_block) {}

void CubicResampler::interpolate(const float* base, double frac, float* out) const noexcept {
  // Catmull-Rom through x[-1], x[0], x[1], x[2]; base points at x[-1].
  const auto t = static_cast<float>(frac);
  const std::size_t c = channels_;
  for (std::size_t ch = 0; ch < c; ++ch) {
    const float xm1 = base[ch];
    const float x0 = base[c + ch];
    const float x1 = base[2 * c + ch];
    const float x2 = base[3 * c + ch];
    const float a = 0.5F * (-xm1 + 3.0F * x0 - 3.0F * x1 + x2);
    const float b = 0.5F * (2.0F * xm1 - 5.0F * x0 + 4.0F * x1 - x2);
    const float d = 0.5F * (x1 - xm1);
    out[ch] = ((a * t + b) * t + d) * t + x0;
  }
}

namespace {
double bessel_i0(double x) {
  double sum = 1.0;
  double term = 1.0;
  for (int k = 1; k < 50; ++k) {
    term *= (x / (2.0 * k)) * (x / (2.0 * k));
    sum += term;
    if (term < 1e-12 * sum) break;
  }
  return sum;
}
}  // namespace

SincResampler::SincResampler(std::uint32_t channels, std::size_t taps, double cutoff, double kaiser_beta,
                             std::size_t phases, std::size_t max_block)
    : BufferedResampler(channels, taps / 2, max_block),
      taps_(taps),
      phases_(phases),
      table_((phases + 1) * taps) {
  const double half = static_cast<double>(taps / 2);
  const double i0b = bessel_i0(kaiser_beta);
  for (std::size_t p = 0; p <= phases_; ++p) {
    const double frac = static_cast<double>(p) / static_cast<double>(phases_);
    double sum = 0.0;
    std::vector<double> row(taps_);
    for (std::size_t k = 0; k < taps_; ++k) {
      // Tap k sits at input index floor(pos) - half + 1 + k; its distance from pos:
      const double d = (static_cast<double>(k) - half + 1.0) - frac;
      const double x = 2.0 * cutoff * d;
      const double sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
      const double r = d / half;
      const double w = std::abs(r) >= 1.0 ? 0.0 : bessel_i0(kaiser_beta * std::sqrt(1.0 - r * r)) / i0b;
      row[k] = 2.0 * cutoff * sinc * w;
      sum += row[k];
    }
    for (std::size_t k = 0; k < taps_; ++k) table_[p * taps_ + k] = static_cast<float>(row[k] / sum);
  }
}

void SincResampler::interpolate(const float* base, double frac, float* out) const noexcept {
  const double fp = frac * static_cast<double>(phases_);
  const auto p = std::min(static_cast<std::size_t>(fp), phases_ - 1);
  const auto mix = static_cast<float>(fp - static_cast<double>(p));
  const float* h0 = &table_[p * taps_];
  const float* h1 = h0 + taps_;
  const std::size_t c = channels_;
  for (std::size_t ch = 0; ch < c; ++ch) {
    float acc0 = 0.0F;
    float acc1 = 0.0F;
    const float* x = base + ch;
    for (std::size_t k = 0; k < taps_; ++k) {
      acc0 += h0[k] * x[k * c];
      acc1 += h1[k] * x[k * c];
    }
    out[ch] = acc0 + mix * (acc1 - acc0);
  }
}

}  // namespace detail
}  // namespace huysync::dsp
