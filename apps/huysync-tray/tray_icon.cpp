#include "tray_icon.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace huysync::tray {
namespace {

struct Rgb {
  double r, g, b;
};

// The mark in a 64-unit square, as apps/webui/src/ui/mark.ts draws it at rest: tapered rods, pivots, a
// crossbar of two waves crossing (the white one over the bob-coloured one), and bobs with a cone ring and a
// dust cap.
constexpr double kRodX[2] = {18.0, 46.0};
constexpr double kPivotY = 8.0;
constexpr double kPivotR = 3.2;
constexpr double kBobY = 47.0;
constexpr double kBobR = 8.2;
constexpr double kRodTopW = 4.6;
constexpr double kRodEndW = 2.4;
constexpr double kBeamY = 25.0;
constexpr double kBeamW = 3.4;
constexpr double kEchoW = 2.2;
constexpr double kWaveH = 6.5;
constexpr double kConeR = 5.3;
constexpr double kConeW = 1.7;
constexpr double kCapR = 2.0;
constexpr int kWaveSteps = 24;

double segment_distance(double px, double py, double ax, double ay, double bx, double by) {
  const double dx = bx - ax;
  const double dy = by - ay;
  const double t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
  return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}

// How much of a pixel `d` units outside a shape covers: one pixel of soft edge, `unit` units wide.
double coverage(double d, double unit) { return std::clamp(0.5 - d / unit, 0.0, 1.0); }

// Distance to one full wave across the crossbar, `h` high (up first when h > 0), as a polyline: the curve
// mark.ts draws (two quadratic halves) sampled finely enough for icon sizes.
double wave_distance(double px, double py, double h) {
  const double x1 = kRodX[0];
  const double x2 = kRodX[1];
  const double half = (x2 - x1) / 2.0;
  const auto at = [&](double u) {  // u in [0, 1] over the whole wave
    const bool first = u < 0.5;
    const double s = first ? u * 2.0 : u * 2.0 - 1.0;
    const double ctrl = first ? -h : h;  // T reflects the control point into the second half
    const double y = 2.0 * (1.0 - s) * s * ctrl;
    return std::array<double, 2>{x1 + (first ? 0.0 : half) + s * half, kBeamY + y};
  };
  double best = 1e9;
  auto prev = at(0.0);
  for (int i = 1; i <= kWaveSteps; ++i) {
    const auto next = at(static_cast<double>(i) / kWaveSteps);
    best = std::min(best, segment_distance(px, py, prev[0], prev[1], next[0], next[1]));
    prev = next;
  }
  return best;
}

Rgb bob_colour(SyncLevel level) {
  switch (level) {
    case SyncLevel::kInSync:
      return {0x86, 0xD4, 0xAE};
    case SyncLevel::kDrifting:
      return {0xE2, 0xC2, 0x7A};
    case SyncLevel::kOut:
      return {0xF0, 0x8C, 0x84};
    case SyncLevel::kBrand:  // the mark as the app's icon (scripts/make_windows_icon.py), not a sync level
      return {0xDC, 0xC7, 0xA2};
    case SyncLevel::kIdle:
      break;
  }
  return {0x9A, 0x9E, 0xA8};
}

}  // namespace

SyncLevel sync_level(std::string_view verdict, bool connected) {
  if (!connected) return SyncLevel::kIdle;
  if (verdict == "in_sync") return SyncLevel::kInSync;
  if (verdict == "acceptable") return SyncLevel::kDrifting;
  if (verdict == "out_of_sync") return SyncLevel::kOut;
  return SyncLevel::kIdle;
}

std::vector<std::uint8_t> icon_argb(int size, SyncLevel level) {
  const auto n = static_cast<std::size_t>(std::max(size, 1));
  std::vector<std::uint8_t> out(n * n * 4, 0);
  const double unit = 64.0 / static_cast<double>(n);  // mark units per pixel
  const Rgb line{0xD9, 0xDB, 0xE1};
  const Rgb bob = bob_colour(level);
  for (std::size_t y = 0; y < n; ++y) {
    for (std::size_t x = 0; x < n; ++x) {
      const double px = (static_cast<double>(x) + 0.5) * unit;
      const double py = (static_cast<double>(y) + 0.5) * unit;
      // Layers from the back: the bob-coloured wave, the white wave, then per pendulum the rod, the pivot
      // and the bob (with its cone and cap darkened in).
      double a = 0.0;
      Rgb c{0, 0, 0};
      const auto over = [&](double cover, const Rgb& col) {
        if (cover <= 0.0) return;
        const double na = cover + a * (1.0 - cover);
        c = {(col.r * cover + c.r * a * (1.0 - cover)) / na, (col.g * cover + c.g * a * (1.0 - cover)) / na,
             (col.b * cover + c.b * a * (1.0 - cover)) / na};
        a = na;
      };
      over(coverage(wave_distance(px, py, -kWaveH) - kEchoW / 2.0, unit), bob);
      over(coverage(wave_distance(px, py, kWaveH) - kBeamW / 2.0, unit), line);
      for (const double rx : kRodX) {
        const double rod_end = kBobY - kBobR + 1.0;
        const double t = std::clamp((py - kPivotY) / (rod_end - kPivotY), 0.0, 1.0);
        const double w = kRodTopW + (kRodEndW - kRodTopW) * t;
        over(coverage(segment_distance(px, py, rx, kPivotY, rx, rod_end) - w / 2.0, unit), line);
        over(coverage(std::hypot(px - rx, py - kPivotY) - kPivotR, unit), line);
        const double d = std::hypot(px - rx, py - kBobY);
        const double in_bob = coverage(d - kBobR, unit);
        if (in_bob > 0.0) {
          // The cone ring and the cap: the bob's colour darkened, as mark.ts lays black over it.
          const double shade = std::max(0.26 * coverage(std::abs(d - kConeR) - kConeW / 2.0, unit),
                                        0.30 * coverage(d - kCapR, unit));
          over(in_bob, Rgb{bob.r * (1.0 - shade), bob.g * (1.0 - shade), bob.b * (1.0 - shade)});
        }
      }
      if (a <= 0.0) continue;
      const std::size_t i = (y * n + x) * 4;
      out[i] = static_cast<std::uint8_t>(std::lround(a * 255.0));
      out[i + 1] = static_cast<std::uint8_t>(std::lround(c.r));
      out[i + 2] = static_cast<std::uint8_t>(std::lround(c.g));
      out[i + 3] = static_cast<std::uint8_t>(std::lround(c.b));
    }
  }
  return out;
}

}  // namespace huysync::tray
