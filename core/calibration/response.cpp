#include "huysync/calibration/response.hpp"

#include <algorithm>
#include <cmath>
#include <complex>

#include "huysync/calibration/fft.hpp"

namespace huysync::calibration {
namespace {

constexpr double kPre = 0.002;             // seconds kept before the arrival: the detection is not exact
constexpr double kEdge = 1.25;             // points this close to the sweep's ends are left out
constexpr double kSmoothing = 1.0 / 12.0;  // half of the 1/6-octave averaging band, in octaves

}  // namespace

std::vector<double> response_grid() {
  std::vector<double> hz;
  for (double f = 50.0; f <= 16000.0 * 1.0001; f *= std::pow(2.0, 1.0 / 6.0)) hz.push_back(f);
  return hz;
}

Response measure_response(std::span<const float> recording, double rate, double arrival_s,
                          std::span<const float> reference, double f_lo, double f_hi, Duration tail) {
  Response r;
  const auto start = static_cast<std::ptrdiff_t>(std::floor((arrival_s - kPre) * rate));
  const auto length = reference.size() + static_cast<std::size_t>(to_seconds(tail) * rate);
  if (start < 0 || static_cast<std::size_t>(start) + length > recording.size() || reference.empty()) {
    r.reason = "the recording does not cover the sweep";
    return r;
  }
  const std::size_t n = next_pow2(length + reference.size());
  Fft fft(n);
  std::vector<std::complex<double>> x(n);
  std::vector<std::complex<double>> s(n);
  for (std::size_t i = 0; i < length; ++i) x[i] = recording[static_cast<std::size_t>(start) + i];
  for (std::size_t i = 0; i < reference.size(); ++i) s[i] = reference[i];
  fft.forward(x);
  fft.forward(s);
  const double bin_hz = rate / static_cast<double>(n);
  for (const double f : response_grid()) {
    if (f < f_lo * kEdge || f > f_hi / kEdge) continue;
    const auto lo = static_cast<std::size_t>(std::ceil(f * std::pow(2.0, -kSmoothing) / bin_hz));
    const auto hi =
        std::min(n / 2, static_cast<std::size_t>(std::floor(f * std::pow(2.0, kSmoothing) / bin_hz)));
    double heard = 0.0;
    double played = 0.0;
    for (std::size_t k = std::max<std::size_t>(lo, 1); k <= hi; ++k) {
      heard += std::norm(x[k]);
      played += std::norm(s[k]);
    }
    if (played <= 0.0 || heard <= 0.0) continue;
    r.hz.push_back(f);
    r.db.push_back(10.0 * std::log10(heard / played));
  }
  r.ok = !r.hz.empty();
  if (!r.ok) r.reason = "no frequency inside the sweep's band";
  return r;
}

Response average(std::span<const Response> repeats) {
  Response out;
  std::vector<double> power;
  int used = 0;
  for (const auto& r : repeats) {
    if (!r.ok) continue;
    if (used == 0) {
      out.hz = r.hz;
      power.assign(r.hz.size(), 0.0);
    }
    if (r.hz != out.hz) continue;
    for (std::size_t i = 0; i < r.db.size(); ++i) power[i] += std::pow(10.0, r.db[i] / 10.0);
    ++used;
  }
  if (used == 0) {
    out.reason = "no repeat could be measured";
    return out;
  }
  for (const double p : power) out.db.push_back(10.0 * std::log10(p / used));
  out.ok = true;
  return out;
}

double level_db(const Response& r) {
  double power = 0.0;
  int n = 0;
  for (std::size_t i = 0; i < r.hz.size(); ++i) {
    if (r.hz[i] < 200.0 || r.hz[i] > 4000.0) continue;
    power += std::pow(10.0, r.db[i] / 10.0);
    ++n;
  }
  return n == 0 ? -120.0 : 10.0 * std::log10(power / n);
}

}  // namespace huysync::calibration
