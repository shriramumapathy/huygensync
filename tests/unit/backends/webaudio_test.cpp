#include "webaudio/webaudio.hpp"

#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "huysync/util/fake_clock.hpp"

using namespace huysync;
using namespace std::chrono_literals;
namespace wa = huysync::backends::webaudio;

namespace {
std::uint64_t first_frame(const std::string& b) {
  std::uint64_t v = 0;
  for (std::size_t i = 0; i < 8; ++i)
    v |= static_cast<std::uint64_t>(static_cast<unsigned char>(b[8 + i])) << (8 * i);
  return v;
}
std::int16_t sample(const std::string& b, std::size_t i) {
  return static_cast<std::int16_t>(
      static_cast<std::uint16_t>(static_cast<unsigned char>(b[wa::kHeaderBytes + 2 * i]) |
                                 (static_cast<unsigned char>(b[wa::kHeaderBytes + 2 * i + 1]) << 8)));
}
}  // namespace

TEST_CASE("blocks carry a header and 16-bit samples, clipped", "[webaudio]") {
  const std::vector<float> s{0.0F, 1.0F, -1.0F, 2.0F, -7.0F, 0.5F};
  const auto b = wa::pack_block(3, 960, s);
  REQUIRE(b.substr(0, 4) == "HSPK");
  REQUIRE(b[4] == 1);
  REQUIRE(b[5] == 2);
  REQUIRE(static_cast<unsigned char>(b[6]) == 3);
  REQUIRE(first_frame(b) == 960);
  REQUIRE(b.size() == wa::kHeaderBytes + 2 * s.size());
  REQUIRE(sample(b, 1) == 32767);
  REQUIRE(sample(b, 2) == -32767);
  REQUIRE(sample(b, 3) == 32767);   // clipped
  REQUIRE(sample(b, 4) == -32767);  // clipped
  REQUIRE(sample(b, 5) == 16384);
}

TEST_CASE("reports from a browser are checked before they are believed", "[webaudio]") {
  const auto r =
      wa::parse_report(R"({"t":"report","gen":2,"played":4800,"at":123456789,"lat":0.02,"under":1})");
  REQUIRE(r);
  REQUIRE(r->played == 4800);
  REQUIRE(r->generation == 2);
  REQUIRE_FALSE(wa::parse_report(R"({"t":"report","gen":2,"played":-1,"at":1,"lat":0,"under":0})"));
  REQUIRE_FALSE(
      wa::parse_report(R"({"t":"report","gen":2,"played":1,"at":1,"lat":5,"under":0})"));  // 5 s latency
  REQUIRE_FALSE(wa::parse_report(R"({"t":"report","gen":2,"played":1,"at":1,"lat":0})"));
  REQUIRE_FALSE(wa::parse_report("not json"));
  REQUIRE(*wa::pong(R"({"t":"ping","c":12.5})", 99) == R"({"c":12.5,"d":99,"t":"pong"})");
  REQUIRE_FALSE(wa::pong(R"({"t":"ping"})", 99));
}

TEST_CASE("a reopened output starts a new generation from frame 0", "[webaudio]") {
  util::FakeClock clock;
  wa::StreamPeer peer(clock, "g1", "Anna");
  std::vector<float> frames(2 * 1500, 0.25F);
  peer.begin(1);
  REQUIRE(peer.push(frames) == 1500);
  peer.begin(2);
  REQUIRE(peer.push(std::span<const float>(frames).first(200)) == 100);
  std::string b;
  REQUIRE(peer.next_block(b));
  REQUIRE(first_frame(b) == 0);
  REQUIRE((b.size() - wa::kHeaderBytes) / 4 == wa::kBlockFrames);
  REQUIRE(peer.next_block(b));
  REQUIRE(first_frame(b) == wa::kBlockFrames);
  REQUIRE((b.size() - wa::kHeaderBytes) / 4 == 540);  // the rest of generation 1, never mixed with 2
  REQUIRE(peer.next_block(b));
  REQUIRE(static_cast<unsigned char>(b[6]) == 2);
  REQUIRE(first_frame(b) == 0);
  REQUIRE_FALSE(peer.next_block(b));
  std::string reply;
  peer.on_text(R"({"t":"ping","c":1})", reply);
  REQUIRE(reply.find("pong") != std::string::npos);
}

TEST_CASE("a guest phone is an output that fills its buffer and follows the phone's reports", "[webaudio]") {
  util::FakeClock clock;
  wa::GuestSpeakers guests(clock);
  auto peer = guests.attach("g1", "Anna");
  auto dev = guests.create(DeviceId{"guest:g1"});
  REQUIRE(dev);
  device::StreamRequest req;
  const auto f = dev->open(req);
  REQUIRE(f.ok());
  const std::int64_t cap = f->buffer_size.count();
  std::vector<float> frames(2 * static_cast<std::size_t>(cap) + 200, 0.1F);
  REQUIRE(dev->wait_writable(0ms) == device::WaitResult::kReady);
  REQUIRE(*dev->write(frames) == static_cast<std::size_t>(cap));  // no more than its buffer
  REQUIRE(dev->wait_writable(0ms) == device::WaitResult::kTimeout);
  auto t = dev->timing();
  REQUIRE(t.frames_queued == cap);
  REQUIRE(t.frames_fixed == 7200);  // the browser's 150 ms
  // The phone played 4800 frames 10 ms ago: by now 5280 have sounded.
  clock.advance(1s);
  std::string reply;
  peer->on_text(R"({"t":"report","gen":1,"played":4800,"at":)" +
                    std::to_string((clock.now() - 10ms).time_since_epoch().count()) +
                    R"(,"lat":0.01,"under":2})",
                reply);
  t = dev->timing();
  REQUIRE(t.frames_queued == cap - 5280 + 480);  // plus the 10 ms of output latency it reported
  REQUIRE(t.xruns == 2);
  REQUIRE(dev->wait_writable(0ms) == device::WaitResult::kReady);
  // Gone: writes fail, and it is no longer listed.
  peer->closed();
  REQUIRE_FALSE(dev->write(frames).ok());
  REQUIRE(guests.enumerate().empty());
}

TEST_CASE("guests are limited, and one who reconnects takes over their output", "[webaudio]") {
  util::FakeClock clock;
  wa::GuestSpeakers guests(clock);
  std::vector<std::string> changes;
  auto sub = guests.on_change([&](device::DeviceChange c, const device::DeviceInfo& i) {
    changes.push_back((c == device::DeviceChange::kAdded ? "+" : "-") + i.id.str());
  });
  std::vector<std::shared_ptr<wa::StreamPeer>> keep;
  for (std::size_t i = 0; i < wa::kMaxGuests; ++i)
    keep.push_back(guests.attach("g" + std::to_string(i), "x"));
  REQUIRE(guests.attach("one-too-many", "x") == nullptr);
  REQUIRE(guests.enumerate().size() == wa::kMaxGuests);
  // g0 again: its output reopens on the new connection; no "removed" in between.
  auto dev = guests.create(DeviceId{"guest:g0"});
  changes.clear();
  auto again = guests.attach("g0", "x");
  REQUIRE(again);
  REQUIRE(changes == std::vector<std::string>{"+guest:g0"});
  REQUIRE(dev->open(device::StreamRequest{}).ok());
  std::vector<float> frames(20, 0.5F);
  REQUIRE(*dev->write(frames) == 10);
  std::string b;
  REQUIRE(again->next_block(b));  // it reaches the new connection
  REQUIRE_FALSE(keep[0]->next_block(b));
}
