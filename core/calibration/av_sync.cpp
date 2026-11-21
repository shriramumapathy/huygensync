#include "huysync/calibration/av_sync.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::calibration {
namespace {

double quantile(std::vector<double> v, double q) {
  if (v.empty()) return 0.0;
  std::sort(v.begin(), v.end());
  const double pos = q * static_cast<double>(v.size() - 1);
  const auto lo = static_cast<std::size_t>(std::floor(pos));
  const auto hi = std::min(lo + 1, v.size() - 1);
  return v[lo] + (v[hi] - v[lo]) * (pos - static_cast<double>(lo));
}

// Upward crossings of `level`, interpolated, at least `gap_ms` apart.
template <typename At>
std::vector<double> rises(std::size_t n, At at, double level, double gap_ms) {
  std::vector<double> out;
  for (std::size_t i = 1; i < n; ++i) {
    const auto [t0, v0] = at(i - 1);
    const auto [t1, v1] = at(i);
    if (!(v0 < level && v1 >= level) || !(t1 > t0)) continue;
    const double t = t0 + (level - v0) / (v1 - v0) * (t1 - t0);
    if (!out.empty() && t - out.back() < gap_ms) continue;
    out.push_back(t);
  }
  return out;
}

}  // namespace

double flash_schedule(int k, const AvConfig& config) {
  // 37 and 100 share no factor: the extra delays visit every 0-99 ms before repeating.
  double t = 0.0;
  for (int i = 1; i <= k; ++i) t += config.period_s * 1000.0 + static_cast<double>((i * 37) % 100);
  return t;
}

std::vector<double> flash_rises(std::span<const VideoSample> frames, const AvConfig& config) {
  if (frames.size() < 3) return {};
  std::vector<double> l;
  for (const auto& f : frames) {
    if (std::isfinite(f.luma) && std::isfinite(f.t_ms)) l.push_back(f.luma);
  }
  const double dark = quantile(l, 0.1);
  const double lit = quantile(l, 0.95);
  if (!(lit > 0.0) || (lit - dark) / lit < config.min_contrast) return {};
  const auto found = rises(
      frames.size(), [&](std::size_t i) { return std::pair{frames[i].t_ms, frames[i].luma}; },
      (dark + lit) / 2.0, config.period_s * 1000.0 / 3.0);
  // Each flash's centroid and area, over the frames around it (trapezoids, so dropped frames only cost
  // resolution). Brightness under a tenth of the way up is taken as dark: noise, not flash.
  std::vector<double> out;
  const double window = config.period_s * 1000.0 / 3.0;
  for (const double r : found) {
    double area = 0.0;
    double moment = 0.0;
    double t0 = 0.0;
    double e0 = 0.0;
    bool first = true;
    for (const auto& f : frames) {
      if (f.t_ms < r - window / 2.0 || f.t_ms > r + window) continue;
      double e = std::clamp((f.luma - dark) / (lit - dark), 0.0, 1.0);
      if (e < 0.1) e = 0.0;
      if (!first) {
        const double dt = f.t_ms - t0;
        area += (e0 + e) / 2.0 * dt;
        moment += (e0 * t0 + e * f.t_ms) / 2.0 * dt;
      }
      first = false;
      t0 = f.t_ms;
      e0 = e;
    }
    out.push_back(area > 0.0 ? moment / area - area / 2.0 : r);
  }
  return out;
}

std::vector<double> click_onsets(double t0_ms, double step_ms, std::span<const float> envelope,
                                 const AvConfig& config) {
  if (envelope.size() < 3 || !(step_ms > 0.0)) return {};
  std::vector<double> v(envelope.begin(), envelope.end());
  const double floor = quantile(v, 0.5);
  const double peak = quantile(v, 0.999);
  if (!(peak > floor * 4.0)) return {};  // nothing stands out
  return rises(
      envelope.size(),
      [&](std::size_t i) {
        return std::pair{t0_ms + static_cast<double>(i) * step_ms, static_cast<double>(envelope[i])};
      },
      (floor + peak) / 2.0, config.period_s * 1000.0 / 3.0);
}

AvResult av_offset(std::span<const double> flashes, std::span<const double> clicks, const AvConfig& config) {
  AvResult r;
  const double half = config.period_s * 1000.0 / 2.0;
  std::vector<double> d;
  for (const double f : flashes) {
    double best = half;
    bool found = false;
    for (const double c : clicks) {
      if (std::abs(c - f) < std::abs(best)) {
        best = c - f;
        found = true;
      }
    }
    if (found) d.push_back(best);
  }
  r.events = static_cast<int>(d.size());
  if (r.events < config.min_events) {
    r.reason = "too few flashes with a click near them (" + std::to_string(r.events) + ")";
    return r;
  }
  // The mean of the middle half: as robust as the median to a stray pairing, and it averages the small
  // per-flash errors (which depend on where in its frame the camera caught each flash) instead of picking
  // one of them.
  {
    std::vector<double> s = d;
    std::sort(s.begin(), s.end());
    const std::size_t lo = s.size() / 4;
    const std::size_t hi = s.size() - lo;
    double sum = 0.0;
    for (std::size_t i = lo; i < hi; ++i) sum += s[i];
    r.offset_ms = sum / static_cast<double>(hi - lo);
  }
  r.spread_ms = quantile(d, 0.75) - quantile(d, 0.25);
  if (r.spread_ms > config.max_spread_ms) {
    r.reason = "the measurements disagree";
    return r;
  }
  r.ok = true;
  return r;
}

}  // namespace huysync::calibration
