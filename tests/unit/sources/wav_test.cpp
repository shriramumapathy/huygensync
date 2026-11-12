#include "wav.hpp"

#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "support/temp_dir.hpp"
#include "support/wav_writer.hpp"

using namespace huysync;
using namespace huysync::sources;
using test::WavSpec;

namespace {
std::span<const std::byte> as_bytes(const std::string& s) {
  return {reinterpret_cast<const std::byte*>(s.data()), s.size()};
}
std::string pattern(std::size_t n) {
  std::string d(n, '\0');
  for (std::size_t i = 0; i < n; ++i) d[i] = static_cast<char>((i * 37 + 11) & 0xFF);
  return d;
}
}  // namespace

TEST_CASE("WAV fixtures in several formats are read byte-exactly", "[sources]") {
  struct Case {
    WavSpec spec;
    timeline::SampleFormat expect;
  };
  const std::vector<Case> cases{
      {WavSpec{1, 2, 48000, 16}, timeline::SampleFormat::kS16},
      {WavSpec{1, 1, 44100, 24}, timeline::SampleFormat::kS24},
      {WavSpec{1, 2, 96000, 32, 24, true}, timeline::SampleFormat::kS32},  // 24-in-32 is left-justified
      {WavSpec{3, 2, 48000, 32, 0, true}, timeline::SampleFormat::kF32},
      {WavSpec{3, 6, 48000, 32}, timeline::SampleFormat::kF32},
      {WavSpec{1, 2, 22050, 16, 0, false, true}, timeline::SampleFormat::kS16},
  };
  test::TempDir dir;
  int i = 0;
  for (const auto& c : cases) {
    const std::size_t frame = static_cast<std::size_t>(c.spec.channels * c.spec.bits / 8);
    const std::string data = pattern(frame * 1000);
    const auto path = dir.path() / ("f" + std::to_string(i++) + ".wav");
    test::write_file(path, test::wav_bytes(c.spec, data));
    auto src = WavSource::open(path);
    INFO(path.string());
    REQUIRE(src.ok());
    REQUIRE((*src)->info().format.sample == c.expect);
    REQUIRE((*src)->info().format.channels == c.spec.channels);
    REQUIRE((*src)->info().format.rate.hz() == c.spec.rate);
    std::string got;
    std::vector<std::byte> buf(777);  // odd-sized reads
    for (;;) {
      auto r = (*src)->read(buf, Duration{0});
      REQUIRE(r.ok());
      got.append(reinterpret_cast<const char*>(buf.data()), r->bytes);
      if (r->end_of_stream) break;
    }
    REQUIRE(got == data);
  }
}

TEST_CASE("a streamed WAV (unknown size) reads to end of file", "[sources]") {
  test::TempDir dir;
  WavSpec spec;
  spec.streamed_size = true;
  const std::string data = pattern(4 * 300);
  test::write_file(dir.path() / "s.wav", test::wav_bytes(spec, data));
  auto src = WavSource::open(dir.path() / "s.wav");
  REQUIRE(src.ok());
  std::vector<std::byte> buf(10000);
  auto r = (*src)->read(buf, Duration{0});
  REQUIRE(r->bytes == data.size());
  REQUIRE(r->end_of_stream);
}

TEST_CASE("malformed WAV headers are rejected", "[sources]") {
  const std::string good = test::wav_bytes(WavSpec{}, pattern(400));
  REQUIRE(parse_wav_header(as_bytes(good)).ok());
  REQUIRE(parse_wav_header(as_bytes(good.substr(0, 20))).error().code == ErrorCode::kCorrupt);
  std::string bad_magic = good;
  bad_magic[0] = 'X';
  REQUIRE_FALSE(parse_wav_header(as_bytes(bad_magic)).ok());
  REQUIRE(parse_wav_header(as_bytes(test::wav_bytes(WavSpec{2, 2, 48000, 4}, "xxxx"))).error().code ==
          ErrorCode::kUnsupported);  // ADPCM
  REQUIRE_FALSE(parse_wav_header(as_bytes(test::wav_bytes(WavSpec{1, 9, 48000, 16}, "xx"))).ok());
  REQUIRE_FALSE(parse_wav_header(as_bytes(test::wav_bytes(WavSpec{1, 2, 0, 16}, "xx"))).ok());
  REQUIRE_FALSE(parse_wav_header(as_bytes(test::wav_bytes(WavSpec{1, 2, 48000, 12}, "xx"))).ok());
  std::string wrong_align = good;
  wrong_align[32] = 3;  // block align field
  REQUIRE(parse_wav_header(as_bytes(wrong_align)).error().code == ErrorCode::kCorrupt);
  std::string data_first = "RIFF";
  test::put32(data_first, 12);
  data_first += "WAVEdata";
  test::put32(data_first, 0);
  REQUIRE_FALSE(parse_wav_header(as_bytes(data_first)).ok());
  REQUIRE(WavSource::open("/nonexistent/x.wav").error().code == ErrorCode::kNotFound);
}
