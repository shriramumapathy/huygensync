#include "huysync/calibration/timebase.hpp"

#include <cmath>
#include <vector>

namespace huysync::calibration {

namespace {

constexpr std::size_t kMinStamps = 4;

struct Line {
  double a = 0.0;  // seconds at frame 0
  double b = 0.0;  // seconds per frame
};

Line least_squares(std::span<const TimeStamp> s, const std::vector<bool>& use, double fixed_slope) {
  double n = 0.0;
  double sx = 0.0;
  double sy = 0.0;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (!use[i]) continue;
    n += 1.0;
    sx += s[i].frame;
    sy += s[i].seconds;
  }
  const double mx = sx / n;
  const double my = sy / n;
  if (fixed_slope > 0.0) return {my - fixed_slope * mx, fixed_slope};
  double sxx = 0.0;
  double sxy = 0.0;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (!use[i]) continue;
    sxx += (s[i].frame - mx) * (s[i].frame - mx);
    sxy += (s[i].frame - mx) * (s[i].seconds - my);
  }
  const double b = sxx > 0.0 ? sxy / sxx : 0.0;
  return {my - b * mx, b};
}

double rms(std::span<const TimeStamp> s, const std::vector<bool>& use, const Line& l) {
  double sum = 0.0;
  double n = 0.0;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (!use[i]) continue;
    const double r = s[i].seconds - (l.a + l.b * s[i].frame);
    sum += r * r;
    n += 1.0;
  }
  return n > 0.0 ? std::sqrt(sum / n) : 0.0;
}

}  // namespace

Timebase fit_timebase(std::span<const TimeStamp> stamps, double nominal_rate, double max_ppm) {
  Timebase t;
  const double nominal = nominal_rate > 0.0 ? 1.0 / nominal_rate : 0.0;
  t.seconds_per_frame = nominal;
  if (stamps.empty() || nominal <= 0.0) return t;
  std::vector<bool> use(stamps.size(), true);
  if (stamps.size() < kMinStamps) {
    const Line l = least_squares(stamps, use, nominal);
    t.offset_s = l.a;
    t.residual_rms_s = rms(stamps, use, l);
    return t;
  }
  const double frames = stamps.back().frame - stamps.front().frame;
  auto fit = [&](double fixed) {
    Line l = least_squares(stamps, use, fixed);
    const bool believable = std::abs(l.b / nominal - 1.0) * 1e6 <= max_ppm && frames > 0.0;
    if (!believable && fixed == 0.0) l = least_squares(stamps, use, nominal);
    return l;
  };
  Line l = fit(0.0);
  const double spread = rms(stamps, use, l);
  std::size_t kept = 0;
  for (std::size_t i = 0; i < stamps.size(); ++i) {
    use[i] = std::abs(stamps[i].seconds - (l.a + l.b * stamps[i].frame)) <= 3.0 * spread + 1e-9;
    kept += use[i] ? 1 : 0;
  }
  if (kept >= kMinStamps)
    l = fit(0.0);
  else
    use.assign(stamps.size(), true);
  t.fitted = true;
  t.offset_s = l.a;
  t.seconds_per_frame = l.b;
  t.residual_rms_s = rms(stamps, use, l);
  return t;
}

}  // namespace huysync::calibration
