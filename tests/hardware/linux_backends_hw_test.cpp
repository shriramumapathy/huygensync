#include <catch2/catch_test_macros.hpp>

#include "huysync/util/system_clock.hpp"
#if defined(HUYSYNC_TEST_BLUEZ)
#include "bluez/bluez_manager.hpp"
#endif
#if defined(HUYSYNC_TEST_PIPEWIRE)
#include "pipewire/pipewire_backend.hpp"
#endif

using namespace huysync;
using namespace std::chrono_literals;

// HARDWARE: these talk to the running BlueZ and PipeWire daemons and play silence on a real sink.
// Labelled "hardware"; never run by the gate. Run by hand: ctest --preset debug -L hardware

#if defined(HUYSYNC_TEST_BLUEZ)
TEST_CASE("BlueZ: lists adapters and paired devices with delay reports", "[hardware]") {
  auto m = backends::bluez::connect_bluez();
  REQUIRE(m.ok());
  for (const auto& d : (*m)->devices()) {
    INFO(d.address.str() << " " << d.name << " paired=" << d.paired << " connected=" << d.connected
                         << " delay=" << (d.delay_report ? to_ms(*d.delay_report) : -1.0));
    SUCCEED();
  }
}
#endif

#if defined(HUYSYNC_TEST_PIPEWIRE)
TEST_CASE("PipeWire: enumerates sinks and plays silence on the first", "[hardware]") {
  util::SystemClock clock;
  auto s = backends::pipewire::connect(clock);
  REQUIRE(s.ok());
  auto p = backends::pipewire::make_provider(*s);
  const auto sinks = p->enumerate();
  REQUIRE_FALSE(sinks.empty());
  auto out = p->create(sinks.front().id);
  REQUIRE(out != nullptr);
  REQUIRE(out->open(device::StreamRequest{}).ok());
  std::vector<float> silence(2 * 480, 0.0F);
  for (int i = 0; i < 100; ++i) {
    REQUIRE(out->wait_writable(500ms) != device::WaitResult::kError);
    REQUIRE(out->write(silence).ok());
  }
  const auto t = out->timing();
  REQUIRE(t.valid);
  REQUIRE(t.frames_written > 0);
}

TEST_CASE("PipeWire: the HuygenSync virtual sink can be captured", "[hardware]") {
  util::SystemClock clock;
  auto s = backends::pipewire::connect(clock);
  REQUIRE(s.ok());
  auto lb = backends::pipewire::make_loopback(*s);
  auto cap = lb->open_loopback();
  REQUIRE(cap.ok());
  REQUIRE((*cap)->open(device::StreamRequest{}).ok());
  std::vector<float> buf(2 * 4800);
  REQUIRE((*cap)->read(buf, 1s).ok());
}
#endif
