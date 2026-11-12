// PipeWire backend: the default on desktop Linux (architecture section 8).
//   provider:  Audio/Sink nodes as outputs, with change notifications from the registry.
//   output:    one pw_stream per sink, pinned to it (no automatic moves, which would break sync). Our
//              output thread fills a lock-free ring; PipeWire's process callback drains it. Timing comes
//              from pw_stream_get_time_n plus the ring fill.
//   loopback:  a virtual sink named "HuygenSync" that any application can play to, captured through its
//              monitor as the system-audio source.
// UNVERIFIED: compiled and unit-tested in its pure parts only; never run against a live PipeWire here.
// Thread-safety: as the interfaces. PipeWire calls are made under the thread-loop lock, never from our
// real-time output thread (which only touches the ring and the stream clock, both lock-free).
#pragma once

#include <memory>

#include "huysync/device/output_device.hpp"
#include "huysync/source/loopback.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::pipewire {

class Session;  // one connection to the PipeWire daemon, shared by everything below

Result<std::shared_ptr<Session>> connect(util::Clock& clock);
std::unique_ptr<device::DeviceProvider> make_provider(std::shared_ptr<Session> session);
std::unique_ptr<source::LoopbackProvider> make_loopback(std::shared_ptr<Session> session);

}  // namespace huysync::backends::pipewire
