#include "webaudio/phone_mic.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include "huysync/util/fake_clock.hpp"

using namespace huysync;
using namespace std::chrono_literals;
namespace wa = huysync::backends::webaudio;

namespace {
// A 1 kHz tone, sample n of the phone's stream.
float tone(std::int64_t n) {
  return 0.5F *
         static_cast<float>(std::sin(2.0 * 3.14159265358979 * 1000.0 * static_cast<double>(n) / 48000.0));
}

// Sends `seconds` of tone from a phone whose clock is `offset_ns` off and `ppm` fast, in 20 ms blocks.
void send(wa::MicFeed& feed, std::int64_t& n, double seconds, double offset_ns, double ppm,
          std::int64_t start_ns) {
  for (int b = 0; b < static_cast<int>(seconds * 50); ++b) {
    std::vector<float> s(960);
    for (auto& v : s) v = tone(n++);
    const double t = static_cast<double>(start_ns) +
                     static_cast<double>(n - 960) * (1e9 / 48000.0) * (1.0 + ppm * 1e-6) + offset_ns;
    feed.on_binary(wa::pack_mic(static_cast<std::int64_t>(t), s));
  }
}
}  // namespace

TEST_CASE("microphone blocks are checked before they are believed", "[webaudio][mic]") {
  const std::vector<float> s{0.5F, -1.0F, 3.0F};
  const auto b = wa::pack_mic(123456789, s);
  const auto m = wa::parse_mic(b);
  REQUIRE(m);
  REQUIRE(m->first_ns == 123456789);
  REQUIRE(m->samples.size() == 3);
  REQUIRE(std::abs(m->samples[0] - 0.5F) < 1e-4F);
  REQUIRE(m->samples[2] == 1.0F);                 // clipped
  REQUIRE_FALSE(wa::parse_mic(b.substr(0, 17)));  // half a sample
  REQUIRE_FALSE(wa::parse_mic("HSPK" + b.substr(4)));
  REQUIRE_FALSE(wa::parse_mic(wa::pack_mic(0, s)));                          // no time
  REQUIRE_FALSE(wa::parse_mic(wa::pack_mic(1, std::vector<float>(48001))));  // more than a second
}

TEST_CASE("a drifting phone is resampled onto this computer's clock", "[webaudio][mic]") {
  util::FakeClock clock;
  wa::MicFeed feed(clock);
  std::int64_t n = 0;
  const std::int64_t start = 1'000'000'000;
  send(feed, n, 4.0, 37e6, 200.0, start);  // four seconds of a phone 200 ppm fast, 37 ms late
  feed.discard();
  send(feed, n, 2.0, 37e6, 200.0, start);
  std::vector<float> out(48000);
  const auto c = feed.read(out, 0ms);
  REQUIRE(c);
  REQUIRE(c->frames > 40000);
  // The first sample handed out: the phone's frame 4 s in, at the time the phone said, on our clock.
  const double t0 = static_cast<double>(c->first_frame_time.time_since_epoch().count());
  const double phone_frame = (t0 - 37e6 - static_cast<double>(start)) / ((1e9 / 48000.0) * (1.0 + 200e-6));
  REQUIRE(std::abs(phone_frame - 4.0 * 48000.0) < 1.0);
  // Every later sample is that tone at our 48 kHz: the phone's 200 ppm are taken out.
  double worst = 0;
  for (std::size_t k = 0; k < c->frames; k += 97) {
    const double x = phone_frame + static_cast<double>(k) / (1.0 + 200e-6);
    const auto expect = 0.5 * std::sin(2.0 * 3.14159265358979 * 1000.0 * x / 48000.0);
    worst = std::max(worst, std::abs(expect - out[k]));
  }
  REQUIRE(worst < 0.01);
  // The next read carries on exactly where this one stopped.
  send(feed, n, 0.5, 37e6, 200.0, start);
  const auto c2 = feed.read(out, 0ms);
  REQUIRE(c2);
  REQUIRE(std::abs(static_cast<double>((c2->first_frame_time - c->first_frame_time).count()) -
                   static_cast<double>(c->frames) * 1e9 / 48000.0) < 1.0);
}

TEST_CASE("a gap while being read is an error; before, it starts again", "[webaudio][mic]") {
  util::FakeClock clock;
  wa::MicFeed feed(clock);
  std::int64_t n = 0;
  send(feed, n, 1.0, 0, 0, 1'000'000'000);
  send(feed, n, 1.0, 0, 0, 1'500'000'000);  // half a second missing: begins again, nothing is read yet
  std::vector<float> out(480);
  REQUIRE(feed.read(out, 0ms));
  send(feed, n, 1.0, 0, 0, 2'000'000'000);  // and again, while reading
  REQUIRE_FALSE(feed.read(out, 0ms));
}

TEST_CASE("reading waits on the clock, and ends when the phone goes", "[webaudio][mic]") {
  util::FakeClock clock;
  wa::PhoneMics mics(clock);
  REQUIRE_FALSE(mics.listening());
  auto first = mics.attach();
  auto second = mics.attach();  // the newest phone listens; the first is told it is over
  REQUIRE_FALSE(first->connected());
  REQUIRE(mics.listening());
  auto dev = mics.open();
  REQUIRE(dev);
  REQUIRE((*dev)->open(device::StreamRequest{}));
  std::vector<float> out(480);
  const auto empty = (*dev)->read(out, 0ms);
  REQUIRE(empty);
  REQUIRE(empty->frames == 0);
  std::string reply;
  second->on_text(R"({"t":"ping","c":3})", reply);
  REQUIRE(reply.find("pong") != std::string::npos);
  second->closed();
  REQUIRE_FALSE((*dev)->read(out, 0ms));
  REQUIRE_FALSE(mics.open());
}
