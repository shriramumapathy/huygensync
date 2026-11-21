// The lip-sync check's analysis against a synthetic film of a flashing screen: a camera whose frames are
// each exposed for a while (a frame exposed as the flash came on is part lit), with noise and dropped
// frames, and a recording of the clicks a known time after each flash.
#include "huysync/calibration/av_sync.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>
#include <vector>

using namespace huysync::calibration;

namespace {

struct Film {
  std::vector<VideoSample> frames;
  std::vector<float> envelope;  // 1 ms steps from 0
};

// Flashes 100 ms long from 1 s on flash_schedule(); clicks `offset_ms` after each. The camera runs at `fps`
// with an exposure of half a frame, starting at a phase of `phase_ms`, and drops `drop` of its frames.
Film film(double offset_ms, double fps, double phase_ms, double drop, int flashes, std::uint32_t seed) {
  std::mt19937 rng(seed);
  std::uniform_real_distribution<double> u(0.0, 1.0);
  std::normal_distribution<double> noise(0.0, 2.0);
  Film f;
  const double end_ms = 1000.0 + flash_schedule(flashes) + 500.0;
  const double frame_ms = 1000.0 / fps;
  const double exposure = frame_ms / 2.0;
  const auto lit = [&](double a, double b) {  // the part of [a, b] the screen was lit
    double on = 0.0;
    for (int k = 0; k < flashes; ++k) {
      const double s = 1000.0 + flash_schedule(k);
      on += std::max(0.0, std::min(b, s + 100.0) - std::max(a, s));
    }
    return on / (b - a);
  };
  for (double t = phase_ms; t < end_ms; t += frame_ms) {
    if (u(rng) < drop) continue;
    f.frames.push_back({t, 20.0 + 180.0 * lit(t - exposure / 2.0, t + exposure / 2.0) + noise(rng)});
  }
  f.envelope.assign(static_cast<std::size_t>(end_ms), 0.0F);
  for (auto& e : f.envelope) e = static_cast<float>(0.01 + 0.005 * u(rng));
  for (int k = 0; k < flashes; ++k) {
    const double c = 1000.0 + flash_schedule(k) + offset_ms;
    for (int i = 0; i < 30; ++i) {  // a click: up in a millisecond, down over thirty
      const auto at = static_cast<std::size_t>(std::floor(c)) + static_cast<std::size_t>(i);
      if (at < f.envelope.size()) f.envelope[at] = static_cast<float>(0.8 * std::exp(-i / 10.0));
    }
  }
  return f;
}

AvResult measure(const Film& f) {
  const auto flashes = flash_rises(f.frames);
  const auto clicks = click_onsets(0.0, 1.0, f.envelope);
  return av_offset(flashes, clicks);
}

}  // namespace

TEST_CASE("av_01_a_60_fps_camera_finds_the_offset_within_2_ms", "[calibration][av]") {
  for (const double offset : {37.0, -12.0, 0.0, 120.0}) {
    for (const double phase : {0.0, 5.3, 11.9}) {
      const auto r = measure(film(offset, 60.0, phase, 0.0, 14, 3));
      INFO("offset " << offset << " phase " << phase << " got " << r.offset_ms << " spread " << r.spread_ms);
      REQUIRE(r.ok);
      REQUIRE(r.events == 14);
      // The click's rise starts on its millisecond: up to 1 ms of that is the synthetic recording's.
      REQUIRE(std::abs(r.offset_ms - offset) < 2.0);
    }
  }
}

TEST_CASE("av_02_dropped_frames_and_a_30_fps_camera_still_land_near_it", "[calibration][av]") {
  const auto dropped = measure(film(37.0, 60.0, 3.1, 0.15, 14, 9));
  INFO(dropped.offset_ms << " " << dropped.spread_ms);
  REQUIRE(dropped.ok);
  REQUIRE(std::abs(dropped.offset_ms - 37.0) < 3.0);
  const auto slow = measure(film(37.0, 30.0, 7.7, 0.0, 14, 4));
  INFO(slow.offset_ms << " " << slow.spread_ms);
  REQUIRE(slow.ok);
  REQUIRE(std::abs(slow.offset_ms - 37.0) < 5.0);  // a frame lasts twice as long
}

TEST_CASE("av_03_too_little_or_nothing_is_refused", "[calibration][av]") {
  const auto few = measure(film(37.0, 60.0, 0.0, 0.0, 6, 1));
  REQUIRE_FALSE(few.ok);
  REQUIRE(few.reason.find("too few") != std::string::npos);
  // A camera that saw no flash: nothing to pair.
  std::vector<VideoSample> dark;
  for (int i = 0; i < 600; ++i) dark.push_back({i * 16.7, 20.0});
  REQUIRE(flash_rises(dark).empty());
  // A recording with no clicks.
  REQUIRE(click_onsets(0.0, 1.0, std::vector<float>(20000, 0.01F)).empty());
}
