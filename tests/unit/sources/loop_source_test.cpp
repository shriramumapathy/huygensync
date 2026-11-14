#include "loop_source.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <filesystem>
#include <string>

#include "default_source_factory.hpp"
#include "support/temp_dir.hpp"
#include "support/wav_writer.hpp"
#include "wav.hpp"

using namespace huysync;
using namespace huysync::sources;

namespace {
std::string pattern(std::size_t n) {
  std::string d(n, '\0');
  for (std::size_t i = 0; i < n; ++i) d[i] = static_cast<char>((i * 37 + 11) & 0xFF);
  return d;
}
std::string read_bytes(source::AudioSource& src, std::size_t n, bool& ended) {
  std::string got(n, '\0');
  auto r = src.read({reinterpret_cast<std::byte*>(got.data()), n}, Duration{0});
  REQUIRE(r);
  got.resize(r->bytes);
  ended = r->end_of_stream;
  return got;
}
}  // namespace

TEST_CASE("a looped file repeats from its start without a gap", "[sources]") {
  test::TempDir dir;
  const auto path = dir.path() / "loop.wav";
  const std::string data = pattern(4 * 250);  // 250 stereo 16-bit frames
  test::write_file(path, test::wav_bytes(test::WavSpec{}, data));
  DefaultSourceFactory factory;
  auto src = factory.create("file", api::Json{{"path", path.string()}, {"loop", true}});
  REQUIRE(src);
  bool ended = false;
  // A read that crosses the end twice comes back full, with the file's bytes repeated in order.
  const std::string got = read_bytes(**src, data.size() * 2 + 400, ended);
  REQUIRE_FALSE(ended);
  REQUIRE(got == data + data + data.substr(0, 400));
  REQUIRE(read_bytes(**src, 600, ended) == data.substr(400, 600));
  REQUIRE_FALSE(ended);
}

TEST_CASE("a file without loop still ends, and loop must be a boolean", "[sources]") {
  test::TempDir dir;
  const auto path = dir.path() / "once.wav";
  const std::string data = pattern(4 * 100);
  test::write_file(path, test::wav_bytes(test::WavSpec{}, data));
  DefaultSourceFactory factory;
  auto src = factory.create("file", api::Json{{"path", path.string()}});
  REQUIRE(src);
  bool ended = false;
  REQUIRE(read_bytes(**src, data.size() + 100, ended) == data);
  REQUIRE(ended);
  REQUIRE_FALSE(factory.create("file", api::Json{{"path", path.string()}, {"loop", "yes"}}));
}

TEST_CASE("a loop ends when the file is empty, disappears or changes format", "[sources]") {
  test::TempDir dir;
  bool ended = false;
  SECTION("an empty file does not spin") {
    const auto path = dir.path() / "empty.wav";
    test::write_file(path, test::wav_bytes(test::WavSpec{}, ""));
    DefaultSourceFactory factory;
    auto src = factory.create("file", api::Json{{"path", path.string()}, {"loop", true}});
    REQUIRE(src);
    REQUIRE(read_bytes(**src, 64, ended).empty());
    REQUIRE(ended);
  }
  SECTION("the file is gone or different at the next pass") {
    const auto path = dir.path() / "a.wav";
    const std::string data = pattern(4 * 50);
    test::write_file(path, test::wav_bytes(test::WavSpec{}, data));
    const bool remove = GENERATE(true, false);
    DefaultSourceFactory factory;
    auto src = factory.create("file", api::Json{{"path", path.string()}, {"loop", true}});
    REQUIRE(src);
    if (remove) {
      std::filesystem::remove(path);
    } else {
      test::write_file(path, test::wav_bytes(test::WavSpec{1, 1, 44100, 16}, data));
    }
    REQUIRE(read_bytes(**src, data.size() + 64, ended) == data);
    REQUIRE(ended);
  }
}
