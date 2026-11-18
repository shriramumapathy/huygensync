#include "mix_source.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include "huysync/util/fake_clock.hpp"

#include "default_source_factory.hpp"
#include "fake/fake_source.hpp"

using namespace huysync;
using namespace huysync::sources;
using backends::fake::FakeSource;
using backends::fake::FakeSourceConfig;
using namespace std::chrono_literals;
using Catch::Approx;

namespace {

FakeSourceConfig tone(double hz, float amp, std::optional<std::int64_t> frames = std::nullopt) {
  FakeSourceConfig c;
  c.name = "tone";
  c.signal = FakeSourceConfig::Signal::kSine;
  c.frequency = hz;
  c.amplitude = amp;
  c.total_frames = frames;
  return c;
}

// Everything `src` delivers for `frames` frames, as float stereo.
std::vector<float> drain(source::AudioSource& src, std::size_t frames, std::size_t block = 480) {
  const auto& fmt = src.info().format;
  std::vector<float> out;
  std::vector<std::byte> buf(block * fmt.bytes_per_frame());
  std::vector<float> samples(block * fmt.channels);
  std::vector<float> stereo(block * 2);
  for (int idle = 0; out.size() < frames * 2 && idle < 3;) {
    auto r = src.read(buf, 0ms);
    REQUIRE(r);
    const std::size_t n = r->bytes / fmt.bytes_per_frame();
    if (n == 0) {
      if (r->end_of_stream) break;
      ++idle;
      continue;
    }
    timeline::to_float(std::span<const std::byte>(buf.data(), n * fmt.bytes_per_frame()), fmt.sample,
                       std::span<float>(samples.data(), n * fmt.channels));
    timeline::to_stereo(std::span<const float>(samples.data(), n * fmt.channels), fmt.channels,
                        std::span<float>(stereo.data(), n * 2));
    out.insert(out.end(), stereo.begin(), stereo.begin() + static_cast<std::ptrdiff_t>(n * 2));
    if (r->end_of_stream) break;
  }
  out.resize(std::min(out.size(), frames * 2));
  return out;
}

std::unique_ptr<source::AudioSource> fake(util::FakeClock& clock, FakeSourceConfig c) {
  return std::make_unique<FakeSource>(std::move(c), clock);
}

}  // namespace

TEST_CASE("the mix is the weighted sum of its sources, sample for sample", "[sources][mix]") {
  util::FakeClock clock;
  auto a = tone(440.0, 0.5F);
  auto b = tone(1000.0, 0.25F);
  b.format.sample = timeline::SampleFormat::kS16;  // another format: converted on the way in
  b.format.channels = 1;                           // mono: both sides
  auto control = std::make_shared<MixControl>(std::vector<float>{0.5F, 2.0F});
  std::vector<std::unique_ptr<source::AudioSource>> kids;
  kids.push_back(fake(clock, a));
  kids.push_back(fake(clock, b));
  auto mix = MixSource::create(std::move(kids), control);
  REQUIRE(mix);
  REQUIRE((*mix)->info().format.sample == timeline::SampleFormat::kF32);
  const std::size_t n = 48000;
  const auto got = drain(**mix, n, 750);  // not the reference's block size, and 48000 / 750 is whole
  // The references, read once for the whole length (a later partial read could start a few frames off).
  FakeSource ra(a, clock);
  FakeSource rb(b, clock);
  const auto xa = drain(ra, n + 4800);
  const auto xb = drain(rb, n);
  REQUIRE(got.size() == n * 2);
  double worst = 0.0;
  for (std::size_t i = 0; i < n * 2; ++i)
    worst = std::max(worst, static_cast<double>(std::abs(got[i] - (0.5F * xa[i] + 2.0F * xb[i]))));
  INFO("worst difference " << worst);
  REQUIRE(worst < 1e-6);
  // A gain changed while playing applies from the next block.
  control->set_gain(1, 0.0F);
  const auto after = drain(**mix, 4800);
  REQUIRE(after.size() == 4800 * 2);
  for (std::size_t i = 0; i < after.size(); ++i) REQUIRE(std::abs(after[i] - 0.5F * xa[n * 2 + i]) < 1e-6);
  control->set_gain(0, -1.0F);  // refused
  REQUIRE(control->gain(0) == 0.5F);
}

TEST_CASE("ducking: down by the depth within the attack, back within the release", "[sources][mix]") {
  util::FakeClock clock;
  // The voice speaks for one second, then ends; the music plays on. The voice's own gain is 0 so the
  // output is the music alone, and its level shows the ducking.
  auto control = std::make_shared<MixControl>(std::vector<float>{1.0F, 0.0F});
  std::vector<std::unique_ptr<source::AudioSource>> kids;
  kids.push_back(fake(clock, tone(1000.0, 0.5F)));
  kids.push_back(fake(clock, tone(300.0, 0.3F, 48000)));
  DuckSettings d;
  d.enabled = true;
  d.voice = 1;
  d.threshold_db = -30.0F;
  d.depth_db = -12.0F;
  d.attack_ms = 20.0F;
  d.release_ms = 400.0F;
  auto mix = MixSource::create(std::move(kids), control, d);
  REQUIRE(mix);
  const auto out = drain(**mix, 48000 * 4);
  // The music's level over 2 ms windows (a whole number of its periods), in dB against its own 0.5.
  const auto level_db = [&](double at_s) {
    const auto start = static_cast<std::size_t>(at_s * 48000.0);
    double peak = 0.0;
    for (std::size_t i = start; i < start + 96; ++i)
      peak = std::max(peak, static_cast<double>(std::abs(out[2 * i])));
    return 20.0 * std::log10(peak / 0.5);
  };
  INFO("start " << level_db(0.0) << ", 1 attack " << level_db(0.02) << ", 5 attacks " << level_db(0.1)
                << ", end of voice " << level_db(0.99) << ", 1 release " << level_db(1.0 + 0.05 + 0.4)
                << ", 6 releases " << level_db(1.0 + 0.05 + 2.4));
  REQUIRE(level_db(0.1) == Approx(-12.0).margin(0.5));  // fully down five attack times in
  REQUIRE(level_db(0.02) < -6.0);                       // most of the way after one attack time
  REQUIRE(level_db(0.02) > -10.0);
  REQUIRE(level_db(0.99) == Approx(-12.0).margin(0.5));  // stays down while the voice speaks
  // After the voice ends (and the 50 ms detector falls under the threshold): one release time brings
  // back about two thirds of the way, six bring it all back.
  REQUIRE(level_db(1.0 + 0.05 + 0.4) > -6.0);
  REQUIRE(level_db(1.0 + 0.05 + 0.4) < -2.0);
  REQUIRE(level_db(1.0 + 0.05 + 2.4) == Approx(0.0).margin(0.1));
  REQUIRE(control->duck_gain() > 0.98F);
}

TEST_CASE("a mix refuses what it cannot play, and ends when every source has ended", "[sources][mix]") {
  util::FakeClock clock;
  auto make = [&](std::vector<FakeSourceConfig> cs, std::vector<float> gains, DuckSettings d = {}) {
    std::vector<std::unique_ptr<source::AudioSource>> kids;
    for (auto& c : cs) kids.push_back(fake(clock, c));
    return MixSource::create(std::move(kids), std::make_shared<MixControl>(gains), d);
  };
  auto slow = tone(440.0, 0.5F);
  slow.format.rate = SampleRate{44100};
  REQUIRE(make({slow}, {1.0F}).error().code == ErrorCode::kUnsupported);
  REQUIRE(make({}, {}).error().code == ErrorCode::kOutOfRange);
  REQUIRE(make({tone(440.0, 0.5F)}, {1.0F, 1.0F}).error().code == ErrorCode::kInvalidArgument);
  DuckSettings d;
  d.enabled = true;
  d.voice = 3;
  REQUIRE(make({tone(1, 0.1F), tone(2, 0.1F)}, {1.0F, 1.0F}, d).error().code == ErrorCode::kOutOfRange);
  // Two sources of different lengths: the mix goes on until the longer one ends.
  auto m = make({tone(440.0, 0.5F, 4800), tone(880.0, 0.5F, 9600)}, {1.0F, 1.0F});
  REQUIRE(m);
  const auto out = drain(**m, 48000);
  REQUIRE(out.size() == 9600 * 2);
  // A source that delivers in small pieces leaves no gaps.
  auto piecemeal = tone(440.0, 0.5F);
  piecemeal.max_bytes_per_read = 100;  // not even a whole number of frames
  auto pm = make({piecemeal}, {1.0F});
  REQUIRE(pm);
  const auto p = drain(**pm, 4800);
  FakeSource ref(tone(440.0, 0.5F), clock);
  const auto r = drain(ref, 4800);
  for (std::size_t i = 0; i < p.size(); ++i) REQUIRE(std::abs(p[i] - r[i]) < 1e-6);
}

TEST_CASE("the factory makes a mix from API parameters and changes its gains while it plays",
          "[sources][mix]") {
  DefaultSourceFactory f;
  const api::Json params{
      {"sources",
       {api::Json{{"kind", "tone"}, {"params", {{"frequency", 440.0}, {"amplitude", 0.5}}}, {"gain", 0.5}},
        api::Json{{"kind", "silence"}}}},
      {"duck", {{"voice", 1}, {"depth_db", -20.0}}}};
  auto mix = f.create("mix", params);
  REQUIRE(mix);
  REQUIRE((*mix)->info().name == "mix of tone silence");
  REQUIRE(f.mix_state() == api::Json::array({api::Json{{"kind", "tone"}, {"gain", 0.5}},
                                             api::Json{{"kind", "silence"}, {"gain", 1.0}}}));
  auto tone_alone = f.create("tone", {{"frequency", 440.0}, {"amplitude", 0.5}});
  const auto ref = drain(**tone_alone, 4800);
  const auto got = drain(**mix, 4800);
  for (std::size_t i = 0; i < got.size(); ++i) REQUIRE(std::abs(got[i] - 0.5F * ref[i]) < 1e-6);
  REQUIRE(f.set_mix_gain(0, 2.0F));
  REQUIRE(f.mix_state()[0]["gain"] == 2.0);
  REQUIRE(f.set_mix_gain(5, 1.0F).error().code == ErrorCode::kOutOfRange);
  // What it refuses.
  REQUIRE(f.create("mix", {{"sources", {api::Json{{"kind", "mix"}}}}}).error().code ==
          ErrorCode::kInvalidArgument);
  REQUIRE(f.create("mix", {{"sources", {api::Json{{"kind", "nope"}}}}}).error().code == ErrorCode::kNotFound);
  REQUIRE_FALSE(f.create("mix", {{"sources", api::Json::array()}}));
  REQUIRE(
      f.create("mix", {{"sources", {api::Json{{"kind", "tone"}}}}, {"duck", {{"voice", 0}}}}).error().code ==
      ErrorCode::kInvalidArgument);  // ducking needs something to duck
  REQUIRE(DefaultSourceFactory().set_mix_gain(0, 1.0F).error().code == ErrorCode::kNotFound);
}
