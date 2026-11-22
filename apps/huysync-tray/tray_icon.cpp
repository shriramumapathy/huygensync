#include "tray_icon.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace huysync::tray {
namespace {

struct Rgb {
  double r, g, b;
};

// The mark in a 64-unit square, as BrandMark.tsx draws it at rest.
constexpr double kRodX[2] = {20.0, 44.0};
constexpr double kPivotY = 8.0;
constexpr double kBobY = 48.0;
constexpr double kBobR = 8.6;
constexpr double kRodW = 4.2;
constexpr double kBeamY = 25.0;
constexpr double kBeamW = 3.6;

double segment_distance(double px, double py, double ax, double ay, double bx, double by) {
  const double dx = bx - ax;
  const double dy = by - ay;
  const double t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0.0, 1.0);
  return std::hypot(px - (ax + t * dx), py - (ay + t * dy));
}

// How much of a pixel `d` units outside a shape covers: one pixel of soft edge, `unit` units wide.
double coverage(double d, double unit) { return std::clamp(0.5 - d / unit, 0.0, 1.0); }

Rgb bob_colour(SyncLevel level) {
  switch (level) {
    case SyncLevel::kInSync:
      return {0x86, 0xD4, 0xAE};
    case SyncLevel::kDrifting:
      return {0xE2, 0xC2, 0x7A};
    case SyncLevel::kOut:
      return {0xF0, 0x8C, 0x84};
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
      double a_line =
          coverage(segment_distance(px, py, kRodX[0], kBeamY, kRodX[1], kBeamY) - kBeamW / 2.0, unit);
      double a_bob = 0.0;
      for (const double rx : kRodX) {
        a_line =
            std::max(a_line, coverage(segment_distance(px, py, rx, kPivotY, rx, kBobY) - kRodW / 2.0, unit));
        a_bob = std::max(a_bob, coverage(std::hypot(px - rx, py - kBobY) - kBobR, unit));
      }
      // The bob over the rod.
      const double a = a_bob + a_line * (1.0 - a_bob);
      if (a <= 0.0) continue;
      const auto mix = [&](double c_bob, double c_line) {
        return static_cast<std::uint8_t>(std::lround((c_bob * a_bob + c_line * a_line * (1.0 - a_bob)) / a));
      };
      const std::size_t i = (y * n + x) * 4;
      out[i] = static_cast<std::uint8_t>(std::lround(a * 255.0));
      out[i + 1] = mix(bob.r, line.r);
      out[i + 2] = mix(bob.g, line.g);
      out[i + 3] = mix(bob.b, line.b);
    }
  }
  return out;
}

}  // namespace huysync::tray
