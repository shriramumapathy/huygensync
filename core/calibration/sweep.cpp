#include "huysync/calibration/sweep.hpp"

#include <cmath>
#include <numbers>
#include <random>

namespace huysync::calibration {
namespace {
std::size_t samples(Duration d, double rate) {
  return static_cast<std::size_t>(std::llround(to_seconds(d) * rate));
}
}  // namespace

std::vector<float> make_sweep(double rate, const SweepConfig& c) {
  const std::size_t n = samples(c.sweep, rate);
  const std::size_t fade = samples(c.fade, rate);
  const double t_total = to_seconds(c.sweep);
  const double k = std::log(c.f_end / c.f_start);
  std::vector<float> out(n);
  for (std::size_t i = 0; i < n; ++i) {
    const double t = static_cast<double>(i) / rate;
    const double phase = 2.0 * std::numbers::pi * c.f_start * t_total / k * (std::exp(t * k / t_total) - 1.0);
    double w = 1.0;
    if (i < fade)
      w = 0.5 - 0.5 * std::cos(std::numbers::pi * static_cast<double>(i) / static_cast<double>(fade));
    if (i + fade >= n)
      w = 0.5 - 0.5 * std::cos(std::numbers::pi * static_cast<double>(n - 1 - i) / static_cast<double>(fade));
    out[i] = static_cast<float>(c.sweep_amplitude * w * std::sin(phase));
  }
  return out;
}

std::vector<float> make_probe(double rate, const SweepConfig& c) {
  std::vector<float> out(samples(c.pilot, rate) + samples(c.gap, rate), 0.0F);
  std::mt19937 rng(c.seed);
  std::normal_distribution<float> noise(0.0F, c.pilot_amplitude);
  const std::size_t pilot = samples(c.pilot, rate);
  for (std::size_t i = 0; i < pilot; ++i) out[i] = noise(rng);
  const auto sweep = make_sweep(rate, c);
  out.insert(out.end(), sweep.begin(), sweep.end());
  return out;
}

Duration sweep_offset(const SweepConfig& c) noexcept { return c.pilot + c.gap; }

}  // namespace huysync::calibration
