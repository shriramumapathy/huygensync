#include "pipewire/pipewire_logic.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace huysync;
using namespace huysync::backends::pipewire;

TEST_CASE("PipeWire sink nodes are classified", "[backends]") {
  const auto bt = node_to_device({{"media.class", "Audio/Sink"},
                                  {"node.name", "bluez_output.AA_BB_CC_DD_EE_01.1"},
                                  {"node.description", "Kitchen JBL"},
                                  {"device.api", "bluez5"},
                                  {"api.bluez5.codec", "aac"}});
  REQUIRE(bt.has_value());
  REQUIRE(bt->kind == device::DeviceKind::kBluetooth);
  REQUIRE(bt->codecs == std::vector<device::Codec>{device::Codec::kAac});
  REQUIRE(bt->id == DeviceId{"pw:bluez_output.AA_BB_CC_DD_EE_01.1"});
  REQUIRE(bt->name == "Kitchen JBL");
  const auto hdmi = node_to_device({{"media.class", "Audio/Sink"},
                                    {"node.name", "alsa_output.pci-0000_00_1f.3.hdmi-stereo"},
                                    {"node.description", "HDMI / DisplayPort"},
                                    {"audio.rate", "44100"}});
  REQUIRE(hdmi->kind == device::DeviceKind::kHdmi);
  REQUIRE(hdmi->rates == std::vector<std::uint32_t>{44100});
  const auto usb = node_to_device({{"media.class", "Audio/Sink"},
                                   {"node.name", "alsa_output.usb-Foo-00.analog-stereo"},
                                   {"device.bus", "usb"}});
  REQUIRE(usb->kind == device::DeviceKind::kUsb);
  REQUIRE(node_to_device({{"media.class", "Audio/Sink"},
                          {"node.name", "alsa_output.pci.analog-stereo"},
                          {"audio.rate", "99999999"}})
              ->rates == std::vector<std::uint32_t>{48000});
  // Not outputs: sources, streams, our own virtual sink, unsafe names.
  REQUIRE_FALSE(node_to_device({{"media.class", "Audio/Source"}, {"node.name", "mic"}}).has_value());
  REQUIRE_FALSE(
      node_to_device({{"media.class", "Stream/Output/Audio"}, {"node.name", "firefox"}}).has_value());
  REQUIRE_FALSE(node_to_device({{"media.class", "Audio/Sink"}, {"node.name", kVirtualSinkName}}).has_value());
  REQUIRE_FALSE(node_to_device({{"media.class", "Audio/Sink"}, {"node.name", "a b;c"}}).has_value());
}

TEST_CASE("PipeWire device ids round-trip", "[backends]") {
  REQUIRE(node_name_from_id(make_device_id("alsa_output.x")) == "alsa_output.x");
  REQUIRE_FALSE(node_name_from_id("alsa:hw:CARD=x,DEV=0").has_value());
  REQUIRE_FALSE(node_name_from_id("pw:").has_value());
}

TEST_CASE("PipeWire stream time becomes queued frames", "[backends]") {
  StreamTime t;
  t.delay = 1024;  // graph samples at 48 kHz
  t.rate_denom = 48000;
  t.queued_bytes = 8 * 256;
  REQUIRE(queued_frames(t, 480, 48000, 8) == 480 + 256 + 1024);
  REQUIRE(queued_frames(t, 0, 44100, 8) == 256 + 1024 * 44100 / 48000);
  t.rate_denom = 0;
  REQUIRE(queued_frames(t, 10, 48000, 8) == 266);
}

TEST_CASE("PipeWire graph delay is reported apart from the fillable queue", "[backends]") {
  StreamTime t;
  t.delay = 9600;  // 200 ms at 48 kHz: a Bluetooth sink's graph delay, larger than any buffer target
  t.rate_denom = 48000;
  REQUIRE(graph_frames(t, 48000) == 9600);
  REQUIRE(graph_frames(t, 44100) == 8820);
  REQUIRE(queued_frames(t, 0, 48000, 8) - graph_frames(t, 48000) == 0);  // nothing fillable is queued
  t.delay = -5;
  REQUIRE(graph_frames(t, 48000) == 0);
}
