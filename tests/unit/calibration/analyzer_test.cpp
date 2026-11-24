#include "huysync/calibration/analyzer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <complex>
#include <numbers>
#include <random>
#include <vector>

#include "huysync/calibration/fft.hpp"
#include "huysync/calibration/sweep.hpp"

using namespace huysync;
using namespace huysync::calibration;

namespace {

// Places `sig` into a recording at a fractional delay (windowed-sinc interpolation), plus reflections.
struct Path {
  double delay_s;
  double gain;
};

std::vector<float> render(const std::vector<float>& sig, double rate, double length_s,
                          const std::vector<Path>& paths, double noise_rms = 0.0, std::uint32_t seed = 1) {
  std::vector<float> out(static_cast<std::size_t>(length_s * rate), 0.0F);
  for (const auto& p : paths) {
    const double d = p.delay_s * rate;
    for (std::size_t i = 0; i < out.size(); ++i) {
      const double src = static_cast<double>(i) - d;
      const auto c = static_cast<long>(std::floor(src));
      double acc = 0.0;
      for (long k = c - 16; k <= c + 16; ++k) {
        if (k < 0 || k >= static_cast<long>(sig.size())) continue;
        const double x = src - static_cast<double>(k);
        const double sinc =
            std::abs(x) < 1e-12 ? 1.0 : std::sin(std::numbers::pi * x) / (std::numbers::pi * x);
        const double w = 0.5 + 0.5 * std::cos(std::numbers::pi * x / 17.0);
        acc += sig[static_cast<std::size_t>(k)] * sinc * w;
      }
      out[i] += static_cast<float>(p.gain * acc);
    }
  }
  if (noise_rms > 0) {
    std::mt19937 rng(seed);
    std::normal_distribution<double> n(0.0, noise_rms);
    for (auto& x : out) x += static_cast<float>(n(rng));
  }
  return out;
}

}  // namespace

TEST_CASE("FFT round-trips and matches a known transform", "[calibration]") {
  Fft f(8);
  std::vector<std::complex<double>> x{1, 0, 0, 0, 0, 0, 0, 0};
  f.forward(x);
  for (const auto& v : x) REQUIRE(std::abs(v - 1.0) < 1e-12);
  std::vector<std::complex<double>> y{1, 2, 3, 4, 5, 6, 7, 8};
  auto z = y;
  f.forward(z);
  REQUIRE(std::abs(z[0] - 36.0) < 1e-9);
  f.inverse(z);
  for (std::size_t i = 0; i < 8; ++i) REQUIRE(std::abs(z[i] - y[i]) < 1e-12);
  REQUIRE(next_pow2(1000) == 1024);
}

TEST_CASE("clean room: arrival found to a fraction of a sample", "[calibration]") {
  const double rate = 48000.0;
  SweepConfig sc;
  const auto ref = make_sweep(rate, sc);
  for (double delay : {0.1, 0.12345, 0.2000208}) {
    const auto rec = render(ref, rate, 0.8, {{delay, 0.3}}, 1e-4);
    const auto d = detect(rec, rate, 0.05, 0.4, ref);
    INFO("delay " << delay << " got " << d.arrival_s << " ptf " << d.peak_to_floor_db);
    REQUIRE(d.ok);
    REQUIRE(std::abs(d.arrival_s - delay) < 0.02e-3);
  }
}

TEST_CASE("finding_26_earliest_peak_and_confidence_gate", "[calibration][regression]") {
  // v12 took the strongest peak and applied it unconditionally. A reflection 6 dB louder than the direct
  // path (a speaker facing away) must not win, and a noise-only window must be rejected.
  const double rate = 48000.0;
  const auto ref = make_sweep(rate, SweepConfig{});
  const auto rec = render(ref, rate, 0.8, {{0.150, 0.15}, {0.1537, 0.30}, {0.161, 0.1}}, 1e-4);
  const auto d = detect(rec, rate, 0.05, 0.4, ref);
  REQUIRE(d.ok);
  REQUIRE(std::abs(d.arrival_s - 0.150) < 0.05e-3);

  const auto noise = render(ref, rate, 0.8, {}, 0.05, 7);
  const auto n = detect(noise, rate, 0.05, 0.4, ref);
  INFO("noise ptf " << n.peak_to_floor_db);
  REQUIRE_FALSE(n.ok);
  REQUIRE_FALSE(n.reason.empty());

  // Three repeats: one bad repeat or a large spread rejects the result.
  Detection a{true, 0.1500, 30, 0.9, ""};
  Detection b{true, 0.1504, 30, 0.9, ""};
  Detection c{true, 0.1502, 30, 0.9, ""};
  const std::vector<Detection> good{a, b, c};
  REQUIRE(combine(good).ok);
  REQUIRE(std::abs(combine(good).value_s - 0.1502) < 1e-12);
  const std::vector<Detection> one_bad{a, b, n};
  REQUIRE_FALSE(combine(one_bad).ok);
  Detection far{true, 0.1530, 30, 0.9, ""};
  const std::vector<Detection> spread{a, b, far};
  REQUIRE_FALSE(combine(spread).ok);
  REQUIRE(combine(spread).reason.find("2 ms") != std::string::npos);
}

TEST_CASE("finding_25_peak_from_envelope", "[calibration][regression]") {
  // v12 picked the peak of a rectified band-limited correlation, which rings at the carrier: with a
  // narrow band the strongest lobe can sit a whole carrier cycle away. The envelope does not.
  const double rate = 48000.0;
  SweepConfig narrow;
  narrow.f_start = 3000.0;
  narrow.f_end = 4500.0;  // a 1.5 kHz band like v12's
  const auto ref = make_sweep(rate, narrow);
  AnalyzerConfig cfg;
  cfg.band_low_hz = 3000.0;
  cfg.band_high_hz = 4500.0;
  cfg.earliest_within_db = 1.0;  // a narrow band has a wide main lobe: only its true peak qualifies
  double worst_env = 0.0;
  double worst_raw = 0.0;
  for (int k = 0; k < 8; ++k) {
    const double delay = 0.1 + k * 0.0000313;
    const auto rec = render(ref, rate, 0.7, {{delay, 0.3}}, 1e-4, static_cast<std::uint32_t>(k + 3));
    const auto d = detect(rec, rate, 0.05, 0.2, ref, cfg);
    INFO("reason " << d.reason << " ptf " << d.peak_to_floor_db);
    REQUIRE(d.ok);
    worst_env = std::max(worst_env, std::abs(d.arrival_s - delay));
    // The v12 method for comparison: argmax of |raw cross-correlation| (no envelope, no interpolation).
    const std::size_t n = next_pow2(rec.size() + ref.size());
    Fft f(n);
    std::vector<std::complex<double>> x(n), s(n);
    for (std::size_t i = 0; i < rec.size(); ++i) x[i] = rec[i];
    for (std::size_t i = 0; i < ref.size(); ++i) s[i] = ref[i];
    f.forward(x);
    f.forward(s);
    for (std::size_t i = 0; i < n; ++i) x[i] *= std::conj(s[i]);
    f.inverse(x);
    std::size_t best = 0;
    for (std::size_t i = 0; i < rec.size(); ++i) {
      if (std::abs(x[i].real()) > std::abs(x[best].real())) best = i;
    }
    worst_raw = std::max(worst_raw, std::abs(static_cast<double>(best) / rate - delay));
  }
  INFO("envelope error " << worst_env * 1e3 << " ms, raw rectified error " << worst_raw * 1e3 << " ms");
  REQUIRE(worst_env < 0.05e-3);
  REQUIRE(worst_env < worst_raw);
}

TEST_CASE("finding_27_shared_band_and_rate_checked", "[calibration][regression]") {
  // v12 gave each speaker its own 1.5 kHz band, reaching Nyquist by speaker 8, and never checked the
  // microphone rate. Here every speaker's probe is the identical sweep in 400 Hz..8 kHz, and the reference
  // is generated at the microphone's negotiated rate.
  SweepConfig sc;
  REQUIRE(sc.f_start == 400.0);
  REQUIRE(sc.f_end == 8000.0);
  REQUIRE(make_probe(48000.0, sc) == make_probe(48000.0, sc));
  const double mic = 44100.0;
  const auto ref = make_sweep(mic, sc);
  REQUIRE(ref.size() == static_cast<std::size_t>(0.3 * mic));
  const auto rec = render(ref, mic, 0.8, {{0.2468, 0.3}}, 1e-4);
  const auto d = detect(rec, mic, 0.05, 0.4, ref);
  REQUIRE(d.ok);
  REQUIRE(std::abs(d.arrival_s - 0.2468) < 0.03e-3);
  // Reading a 44.1 kHz recording as if it were 48 kHz would be 8 % off: the rate matters.
  const auto wrong = detect(rec, 48000.0, 0.05, 0.4, make_sweep(48000.0, sc));
  REQUIRE((!wrong.ok || std::abs(wrong.arrival_s - 0.2468) > 1e-3));
}

TEST_CASE("clipped or short recordings are rejected", "[calibration]") {
  const double rate = 48000.0;
  const auto ref = make_sweep(rate, SweepConfig{});
  auto rec = render(ref, rate, 0.8, {{0.2, 4.0}});
  for (auto& x : rec) x = std::clamp(x, -1.0F, 1.0F);
  const auto d = detect(rec, rate, 0.05, 0.4, ref);
  REQUIRE_FALSE(d.ok);
  REQUIRE(d.reason.find("clipped") != std::string::npos);
  const std::vector<float> tiny(100, 0.0F);
  REQUIRE_FALSE(detect(tiny, rate, 0.0, 0.4, ref).ok);
}

TEST_CASE("a programme transient is not mistaken for a sweep", "[calibration]") {
  // A step (a drum hit, a sawtooth wrap) whitens into a sharp peak but does not resemble the sweep.
  const double rate = 48000.0;
  const auto ref = make_sweep(rate, SweepConfig{});
  std::vector<float> rec(static_cast<std::size_t>(0.8 * rate), 0.0F);
  for (std::size_t i = static_cast<std::size_t>(0.2 * rate); i < rec.size(); ++i) rec[i] = 0.3F;
  std::mt19937 rng(5);
  std::normal_distribution<float> n(0.0F, 1e-4F);
  for (auto& x : rec) x += n(rng);
  const auto d = detect(rec, rate, 0.05, 0.4, ref);
  INFO("ptf " << d.peak_to_floor_db << " match " << d.match);
  REQUIRE_FALSE(d.ok);
}

TEST_CASE("a small speaker with no bass, played loud, is still measured", "[calibration]") {
  // Seen on a laptop (2026-11-24): its own speakers next to its own microphone. Nothing below a few
  // hundred hertz comes out, and the little drivers distort when loud, so the recording matched the whole
  // sweep poorly although its arrival in the measured band was clear. The check compares within the band.
  const double rate = 48000.0;
  const auto ref = make_sweep(rate, SweepConfig{});
  const std::size_t n = next_pow2(ref.size() * 2);
  std::vector<std::complex<double>> spec(n);
  for (std::size_t i = 0; i < ref.size(); ++i) spec[i] = ref[i];
  const Fft fft(n);
  fft.forward(spec);
  for (std::size_t k = 0; k < n; ++k) {
    const double hz = static_cast<double>(std::min(k, n - k)) * rate / static_cast<double>(n);
    if (hz < 600.0 || hz > 12000.0) spec[k] = 0.0;  // a laptop speaker and an internal microphone
  }
  fft.inverse(spec);
  std::vector<float> small(ref.size());
  for (std::size_t i = 0; i < small.size(); ++i) {
    small[i] = static_cast<float>(std::tanh(4.0 * spec[i].real()) / 4.0);  // driven into distortion
  }
  const double delay = 0.1234;
  const auto rec = render(small, rate, 0.8, {{delay, 0.6}, {delay + 0.0021, 0.3}}, 1e-4);
  const auto d = detect(rec, rate, 0.05, 0.4, ref);
  INFO("got " << d.arrival_s << " match " << d.match << " ptf " << d.peak_to_floor_db << " " << d.reason);
  REQUIRE(d.ok);
  REQUIRE(std::abs(d.arrival_s - delay) < 0.05e-3);
}

TEST_CASE("low rumble, hum and a DC offset do not hide a clear arrival", "[calibration]") {
  // Seen on a laptop (2026-11-24, job 1): its own speakers, three sweeps found at +2.2 ms within 0.14 ms of
  // each other, 23 dB above the floor, all rejected with a match of 0.02 to 0.05. An internal microphone
  // records far more below the measured band (fan, hum, its own offset) than the sweep brings into it, and
  // a match over the whole band was mostly that. The match is taken in the band the arrival is found in.
  const double rate = 48000.0;
  const auto ref = make_sweep(rate, SweepConfig{});
  const double delay = 0.15;
  auto rec = render(ref, rate, 0.8, {{delay, 0.02}}, 2e-4);
  std::mt19937 rng(9);
  std::normal_distribution<double> n(0.0, 1.0);
  double rumble = 0.0;
  for (std::size_t i = 0; i < rec.size(); ++i) {
    const double t = static_cast<double>(i) / rate;
    rumble = 0.999 * rumble + 0.02 * n(rng);  // fan rumble, mostly below 100 Hz
    rec[i] += static_cast<float>(0.05 + 0.08 * std::sin(2.0 * std::numbers::pi * 50.0 * t) + 0.3 * rumble);
  }
  const auto d = detect(rec, rate, 0.05, 0.4, ref);
  INFO("got " << d.arrival_s << " match " << d.match << " ptf " << d.peak_to_floor_db << " " << d.reason);
  REQUIRE(d.ok);
  REQUIRE(std::abs(d.arrival_s - delay) < 0.05e-3);
}
