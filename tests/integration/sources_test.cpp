#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cstring>
#include <random>
#include <thread>

#include <unistd.h>

#include "huysync/util/fake_clock.hpp"

#include "default_source_factory.hpp"
#include "ingest_worker.hpp"
#include "network_source.hpp"
#include "pipe_source.hpp"
#include "support/temp_dir.hpp"
#include "support/wav_writer.hpp"
#if defined(HUYSYNC_TEST_FFMPEG)
#include "ffmpeg_source.hpp"
#endif

using namespace huysync;
using namespace huysync::sources;
using namespace std::chrono_literals;

namespace {

Token token(std::uint8_t s) {
  Token t{};
  for (std::size_t i = 0; i < t.size(); ++i) t[i] = static_cast<std::uint8_t>(s * 3 + i);
  return t;
}

std::vector<std::byte> pcm(std::size_t n, std::uint32_t seed) {
  std::vector<std::byte> v(n);
  std::mt19937 rng(seed);
  for (auto& b : v) b = static_cast<std::byte>(rng());
  return v;
}

// Reads until `want` bytes arrived or `tries` reads (each with a short timeout) produced nothing.
std::vector<std::byte> drain(source::AudioSource& s, std::size_t want, int tries = 200) {
  std::vector<std::byte> got;
  std::vector<std::byte> buf(4096);
  while (got.size() < want && tries > 0) {
    auto r = s.read(buf, 20ms);
    REQUIRE(r.ok());
    if (r->bytes == 0) --tries;
    got.insert(got.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(r->bytes));
  }
  return got;
}

}  // namespace

TEST_CASE("pipe source reads what a writer sends, then ends", "[sources][integration]") {
  int fds[2];
  REQUIRE(::pipe(fds) == 0);
  const timeline::AudioFormat fmt{SampleRate{44100}, 2, timeline::SampleFormat::kS16};
  auto src = PipeSource::adopt(fds[0], fmt, source::SourceClock::kLive, "test-pipe");
  REQUIRE(src.ok());
  const auto data = pcm(100003, 1);  // not a whole number of frames per write
  std::atomic<bool> write_failed{false};
  std::jthread writer([&] {  // no assertions on this thread: Catch2's are not thread-safe
    std::size_t off = 0;
    while (off < data.size()) {
      const std::size_t n = std::min<std::size_t>(997, data.size() - off);
      if (::write(fds[1], data.data() + off, n) != static_cast<ssize_t>(n)) write_failed = true;
      off += n;
    }
    ::close(fds[1]);
  });
  std::vector<std::byte> got;
  std::vector<std::byte> buf(4096);
  for (int i = 0; i < 100000; ++i) {
    auto r = (*src)->read(buf, 100ms);
    REQUIRE(r.ok());
    got.insert(got.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(r->bytes));
    if (r->end_of_stream) break;
  }
  writer.join();
  REQUIRE_FALSE(write_failed.load());
  REQUIRE(got == data);
}

TEST_CASE("network source: fragments, pauses and reconnects", "[sources][integration]") {
  NetworkSourceConfig cfg;
  cfg.token = token(1);
  cfg.format = timeline::AudioFormat{SampleRate{48000}, 2, timeline::SampleFormat::kS24};
  auto src = NetworkSource::listen(cfg);
  REQUIRE(src.ok());
  REQUIRE((*src)->info().clock == source::SourceClock::kLive);
  auto& s = **src;

  auto sender = NetworkSender::connect("127.0.0.1", s.port());
  REQUIRE(sender.ok());
  // Header and blocks split at arbitrary byte boundaries, blocks not aligned to frames.
  std::vector<std::byte> stream = encode_header(cfg.format, cfg.token);
  const auto data = pcm(50001, 2);
  for (std::size_t off = 0; off < data.size();) {
    const std::size_t n = std::min<std::size_t>(1237, data.size() - off);
    const auto blk = encode_block(std::span<const std::byte>(data).subspan(off, n));
    stream.insert(stream.end(), blk.begin(), blk.end());
    off += n;
  }
  std::mt19937 rng(9);
  const std::size_t half = stream.size() / 2;
  for (std::size_t off = 0; off < half;) {
    const std::size_t n = std::min<std::size_t>(1 + rng() % 50, half - off);
    REQUIRE(sender->send_raw(std::span<const std::byte>(stream).subspan(off, n)).ok());
    off += n;
  }
  auto first = drain(s, 1, 50);
  // A pause: many reads find nothing. v12 counted one second of silence as a disconnect; here the
  // client stays connected however many empty reads pass.
  std::vector<std::byte> buf(4096);
  for (int i = 0; i < 100; ++i) {
    auto r = s.read(buf, 0ms);
    REQUIRE(r.ok());
    first.insert(first.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(r->bytes));
  }
  REQUIRE(s.client_connected());
  REQUIRE(sender->send_raw(std::span<const std::byte>(stream).subspan(half)).ok());
  auto rest = drain(s, data.size() - first.size());
  first.insert(first.end(), rest.begin(), rest.end());
  REQUIRE(first == data);  // byte-exact

  // Abrupt disconnect, then a new sender is accepted.
  sender->close();
  (void)drain(s, 1, 5);
  REQUIRE_FALSE(s.client_connected());
  auto again = NetworkSender::connect("127.0.0.1", s.port());
  REQUIRE(again.ok());
  REQUIRE(again->send_header(cfg.format, cfg.token).ok());
  const auto more = pcm(600, 3);
  REQUIRE(again->send_block(more).ok());
  REQUIRE(drain(s, more.size()) == more);
}

TEST_CASE("finding_02_network_source_requires_token", "[sources][integration][regression]") {
  // v12 accepted raw PCM on port 9878 from any host. Here the listener is on localhost, a sender needs
  // the pairing token and the declared format, and the factory refuses a network source without a token.
  NetworkSourceConfig cfg;
  cfg.token = token(5);
  cfg.format = timeline::AudioFormat{};
  auto src = NetworkSource::listen(cfg);
  REQUIRE(src.ok());
  auto& s = **src;
  {
    auto bad = NetworkSender::connect("127.0.0.1", s.port());
    REQUIRE(bad->send_header(cfg.format, token(6)).ok());  // wrong token
    REQUIRE(bad->send_block(pcm(800, 1)).ok());
    REQUIRE(drain(s, 1, 10).empty());
    REQUIRE(bad->closed_by_peer());
  }
  {
    auto bad = NetworkSender::connect("127.0.0.1", s.port());
    timeline::AudioFormat other = cfg.format;
    other.rate = SampleRate{44100};
    REQUIRE(bad->send_header(other, cfg.token).ok());  // right token, undeclared format
    REQUIRE(drain(s, 1, 10).empty());
    REQUIRE(bad->closed_by_peer());
  }
  REQUIRE(s.rejected_clients() >= 2);
  NetworkSourceConfig remote = cfg;
  remote.bind = "0.0.0.0";
  REQUIRE(NetworkSource::listen(remote).error().code == ErrorCode::kPermission);
  DefaultSourceFactory f;
  const api::Json no_token{{"rate", 48000}, {"channels", 2}, {"format", "f32"}};
  REQUIRE_FALSE(f.create("network", no_token).ok());
  api::Json short_token = no_token;
  short_token["token"] = "abcd";
  REQUIRE(f.create("network", short_token).error().code == ErrorCode::kInvalidArgument);
}

TEST_CASE("finding_19_declared_sources_actually_work", "[sources][integration][regression]") {
  // v12 parsed --source and stdin and never read them. Every kind the factory declares here delivers
  // audio into the timeline through the real ingest path.
  test::TempDir dir;
  test::WavSpec spec;
  std::string wav_data(4 * 48000, '\0');
  for (std::size_t i = 0; i < wav_data.size(); ++i) wav_data[i] = static_cast<char>((i * 7) & 0x3F);
  test::write_file(dir.path() / "a.wav", test::wav_bytes(spec, wav_data));
  int fds[2];
  REQUIRE(::pipe(fds) == 0);
  const std::string fifo_path = "/dev/fd/" + std::to_string(fds[0]);

  DefaultSourceFactory factory;
  std::vector<std::string> kinds;
  for (const auto& k : factory.kinds()) kinds.push_back(k.name);
  REQUIRE(kinds == std::vector<std::string>{"tone", "silence", "click", "file", "pipe", "network", "mix"});

  struct Made {
    std::string kind;
    std::unique_ptr<source::AudioSource> src;
  };
  std::vector<Made> made;
  made.push_back({"tone", std::move(factory.create("tone", {{"frequency", 440}}).value())});
  made.push_back({"click", std::move(factory.create("click", {{"period_ms", 100}}).value())});
  made.push_back(
      {"file", std::move(factory.create("file", {{"path", (dir.path() / "a.wav").string()}}).value())});
  made.push_back({"pipe", std::move(factory
                                        .create("pipe", {{"path", fifo_path},
                                                         {"rate", 48000},
                                                         {"channels", 2},
                                                         {"format", "s16"},
                                                         {"clock", "pulled"}})
                                        .value())});
  auto net = factory.create(
      "network", {{"token", token_to_hex(token(2))}, {"rate", 48000}, {"channels", 2}, {"format", "s16"}});
  REQUIRE(net.ok());
  auto* net_src = dynamic_cast<NetworkSource*>(net->get());
  made.push_back({"network", std::move(net).value()});

  // Feed the pipe and the network sender.
  const std::vector<std::byte> feed = pcm(4 * 9600, 4);
  REQUIRE(::write(fds[1], feed.data(), feed.size()) == static_cast<ssize_t>(feed.size()));
  auto sender = NetworkSender::connect("127.0.0.1", net_src->port());
  REQUIRE(
      sender->send_header(timeline::AudioFormat{SampleRate{48000}, 2, timeline::SampleFormat::kS16}, token(2))
          .ok());
  for (int b = 0; b < 4; ++b)
    REQUIRE(
        sender->send_block(std::span<const std::byte>(feed).subspan(static_cast<std::size_t>(b) * 9600, 9600))
            .ok());

  for (auto& m : made) {
    INFO(m.kind);
    util::FakeClock clock;
    timeline::TimelineRing ring(Frames{1 << 16}, 2);
    util::SeqLock<engine::detail::ScheduleState> schedule;
    schedule.store(engine::detail::ScheduleState{true, clock.now().time_since_epoch().count(), 0});
    engine::detail::IngestWorker ingest(ring, schedule, clock, 60ms, sync::IngestControllerConfig{});
    REQUIRE(ingest.offer(std::move(m.src)).ok());
    for (int i = 0; i < 200; ++i) {
      clock.advance(1ms);
      ingest.tick(m.kind == "network" ? 5ms : 0ms);
    }
    std::vector<float> out(2 * 2000);
    const auto pos = ring.write_position().value();
    REQUIRE(pos > 2000);
    (void)ring.read(TimelinePos{pos - 2000}, out);
    float peak = 0.0F;
    for (float v : out) peak = std::max(peak, std::abs(v));
    REQUIRE(peak > 0.001F);  // real audio, not silence
  }
  ::close(fds[1]);
}

#if defined(HUYSYNC_TEST_FFMPEG)
TEST_CASE("FFmpeg decodes a file to float at 48 kHz", "[sources][integration]") {
  test::TempDir dir;
  test::WavSpec spec;
  spec.channels = 1;
  spec.rate = 48000;
  std::string data(2 * 48000, '\0');
  for (std::size_t i = 0; i < 48000; ++i) {
    const auto v =
        static_cast<std::int16_t>(10000 * std::sin(2 * 3.14159265 * 440 * static_cast<double>(i) / 48000));
    std::memcpy(&data[2 * i], &v, 2);
  }
  test::write_file(dir.path() / "m.wav", test::wav_bytes(spec, data));
  auto src = open_ffmpeg_source((dir.path() / "m.wav").string());
  REQUIRE(src.ok());
  REQUIRE((*src)->info().format.sample == timeline::SampleFormat::kF32);
  REQUIRE((*src)->info().format.channels == 1);  // mono stays mono; ingest duplicates it
  std::vector<std::byte> all;
  std::vector<std::byte> buf(10000);
  for (int i = 0; i < 1000; ++i) {
    auto r = (*src)->read(buf, 0ms);
    REQUIRE(r.ok());
    all.insert(all.end(), buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(r->bytes));
    if (r->end_of_stream) break;
  }
  REQUIRE(all.size() >= 4 * 47000);
  std::vector<float> f(all.size() / 4);
  std::memcpy(f.data(), all.data(), f.size() * 4);
  float peak = 0.0F;
  for (float v : f) peak = std::max(peak, std::abs(v));
  REQUIRE(std::abs(peak - 10000.0F / 32768.0F) < 0.01F);
  REQUIRE_FALSE(open_ffmpeg_source((dir.path() / "missing.mp3").string()).ok());
}

TEST_CASE("FFmpeg starts a file at a given media time, to the sample, and says what it holds",
          "[sources][integration][watch]") {
  test::TempDir dir;
  test::WavSpec spec;
  spec.channels = 1;
  spec.rate = 48000;
  // Each sample holds its own index (modulo 30000), so where the sound starts can be read off it.
  std::string data(2 * 96000, '\0');
  for (std::size_t i = 0; i < 96000; ++i) {
    const auto v = static_cast<std::int16_t>(i % 30000);
    std::memcpy(&data[2 * i], &v, 2);
  }
  const auto file = (dir.path() / "Count.wav").string();
  test::write_file(file, test::wav_bytes(spec, data));
  auto src = open_ffmpeg_source(file, 0.5);
  REQUIRE(src.ok());
  std::vector<std::byte> buf(4 * 64);
  auto r = (*src)->read(buf, 0ms);
  REQUIRE(r.ok());
  REQUIRE(r->bytes >= 4 * 8);
  float first = 0.0F;
  std::memcpy(&first, buf.data(), 4);
  REQUIRE(std::abs(first * 32768.0F - 24000.0F) <= 1.0F);  // sample 24000 = 0.5 s

  const auto info = probe_media(file);
  REQUIRE(info.ok());
  REQUIRE(std::abs(info->duration_s - 2.0) < 0.01);
  REQUIRE_FALSE(info->has_video());  // sound only
  REQUIRE(info->audio_codec == "pcm_s16le");
  REQUIRE(info->title == "Count");
  REQUIRE_FALSE(probe_media((dir.path() / "missing.mkv").string()).ok());
}
#endif
