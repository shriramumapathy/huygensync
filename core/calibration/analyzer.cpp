#include "huysync/calibration/analyzer.hpp"

#include <algorithm>
#include <cmath>
#include <complex>

#include "huysync/calibration/fft.hpp"

namespace huysync::calibration {

Detection detect(std::span<const float> recording, double rate, double window_start_s, double window_len_s,
                 std::span<const float> reference, const AnalyzerConfig& cfg) {
  Detection d;
  const auto start = static_cast<std::ptrdiff_t>(std::floor(window_start_s * rate));
  const auto lags = static_cast<std::ptrdiff_t>(std::ceil(window_len_s * rate));
  const auto ref_len = static_cast<std::ptrdiff_t>(reference.size());
  if (start < 0 || lags <= 0 || ref_len == 0 ||
      start + lags + ref_len > static_cast<std::ptrdiff_t>(recording.size())) {
    d.reason = "the recording does not cover the search window";
    return d;
  }
  const std::span<const float> seg =
      recording.subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(lags + ref_len));
  const auto clipped =
      std::count_if(seg.begin(), seg.end(), [&](float x) { return std::abs(x) >= cfg.clip_level; });
  if (static_cast<double>(clipped) > cfg.max_clipped_fraction * static_cast<double>(seg.size())) {
    d.reason = "the recording is clipped";
    return d;
  }

  const std::size_t n = next_pow2(seg.size() + reference.size());
  const Fft fft(n);
  std::vector<std::complex<double>> x(n);
  std::vector<std::complex<double>> s(n);
  for (std::size_t i = 0; i < seg.size(); ++i) x[i] = seg[i];
  for (std::size_t i = 0; i < reference.size(); ++i) s[i] = reference[i];
  fft.forward(x);
  fft.forward(s);
  // Cross-spectrum whitened by the reference (sweep deconvolution) inside the band, then the analytic
  // signal: positive frequencies only, doubled. Whitening by the reference sharpens peaks like PHAT but,
  // unlike PHAT on the cross-spectrum, keeps the paths' relative amplitudes: PHAT would push a direct path
  // 6 dB below a reflection to about 12 dB below it, out of reach of the earliest-peak rule.
  const auto lo = static_cast<std::size_t>(std::ceil(cfg.band_low_hz * static_cast<double>(n) / rate));
  const auto hi = std::min(
      static_cast<std::size_t>(std::floor(cfg.band_high_hz * static_cast<double>(n) / rate)), n / 2 - 1);
  double s_max = 0.0;
  for (std::size_t k = lo; k <= hi; ++k) s_max = std::max(s_max, std::norm(s[k]));
  const double eps = 1e-3 * s_max;  // regularisation where the sweep has little energy (band edges)
  std::vector<std::complex<double>> r(n, {0.0, 0.0});
  for (std::size_t k = lo; k <= hi; ++k) r[k] = 2.0 * x[k] * std::conj(s[k]) / (std::norm(s[k]) + eps);
  fft.inverse(r);
  // The recording and the reference as they are inside the band, for the shape check below: what a
  // microphone records outside it (fan rumble, mains hum, its own offset) says nothing about the sweep.
  auto in_band = [&](std::vector<std::complex<double>>& v) {
    for (std::size_t k = 0; k < n; ++k) {
      const std::size_t f = std::min(k, n - k);
      if (f < lo || f > hi) v[k] = 0.0;
    }
    fft.inverse(v);
  };
  in_band(x);
  in_band(s);
  std::vector<double> env(static_cast<std::size_t>(lags) + 1);
  for (std::size_t i = 0; i < env.size(); ++i) env[i] = std::abs(r[i]);

  const auto max_it = std::max_element(env.begin(), env.end());
  const double peak = *max_it;
  std::vector<double> sorted = env;
  std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2),
                   sorted.end());
  const double floor = std::max(sorted[sorted.size() / 2], 1e-30);
  d.peak_to_floor_db = 20.0 * std::log10(peak / floor);
  if (d.peak_to_floor_db < cfg.min_peak_to_floor_db) {
    d.reason = "no clear arrival (peak-to-floor too low)";
    return d;
  }
  // Earliest local maximum within `earliest_within_db` of the largest.
  const double threshold = peak * std::pow(10.0, -cfg.earliest_within_db / 20.0);
  std::size_t best = static_cast<std::size_t>(max_it - env.begin());
  for (std::size_t i = 0; i < env.size(); ++i) {
    if (env[i] < threshold) continue;
    const bool left = i == 0 || env[i] >= env[i - 1];
    const bool right = i + 1 == env.size() || env[i] >= env[i + 1];
    if (left && right) {
      best = i;
      break;
    }
  }
  // Sub-sample refinement by a parabola through the envelope peak.
  double frac = 0.0;
  if (best > 0 && best + 1 < env.size()) {
    const double a = env[best - 1];
    const double b = env[best];
    const double c = env[best + 1];
    const double den = a - 2.0 * b + c;
    if (std::abs(den) > 1e-30) frac = std::clamp(0.5 * (a - c) / den, -0.5, 0.5);
  }
  // Does the recording at that arrival actually look like the sweep, within the band?
  double xy = 0.0;
  double xx = 0.0;
  double yy = 0.0;
  const std::size_t lag = best;
  for (std::size_t i = 0; i < reference.size(); ++i) {
    const double xv = x[lag + i].real();
    const double yv = s[i].real();
    xy += xv * yv;
    xx += xv * xv;
    yy += yv * yv;
  }
  d.match = (xx > 0.0 && yy > 0.0) ? std::abs(xy) / std::sqrt(xx * yy) : 0.0;
  d.arrival_s = (static_cast<double>(start) + static_cast<double>(best) + frac) / rate;
  if (d.match < cfg.min_match) {
    d.reason = "the arrival does not look like the sweep";
    return d;
  }
  d.ok = true;
  return d;
}

Combined combine(std::span<const Detection> repeats, double max_spread_s, int min_valid) {
  Combined c;
  std::vector<double> v;
  std::string first_reason;
  for (const auto& d : repeats) {
    if (d.ok) {
      v.push_back(d.arrival_s);
    } else if (first_reason.empty()) {
      first_reason = d.reason;
    }
  }
  c.valid = static_cast<int>(v.size());
  if (c.valid < min_valid) {
    c.reason = first_reason.empty() ? "not enough valid repeats" : first_reason;
    return c;
  }
  std::sort(v.begin(), v.end());
  c.spread_s = v.back() - v.front();
  c.value_s = v[v.size() / 2];
  if (c.spread_s > max_spread_s) {
    c.reason = "repeats disagree by more than 2 ms";
    return c;
  }
  c.ok = true;
  return c;
}

}  // namespace huysync::calibration
