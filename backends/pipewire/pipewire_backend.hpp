// PipeWire as an input only. HuygenSync never plays through a sound server (architecture section 8,
// "Why no sound server in the output path"); this file only lets other applications play *to* HuygenSync:
//   loopback:  a virtual sink named "HuygenSync" that any application can play to, captured through its
//              monitor as the system-audio source. Its volume (the desktop's volume keys) follows and
//              is followed by the group volume: the monitor is taken before the sink's volume, so that
//              volume is applied once, by the group.
// UNVERIFIED: compiled only; never run against a live PipeWire here.
// Thread-safety: as the interfaces. PipeWire calls are made under the thread-loop lock; the process
// callback only touches a lock-free ring.
#pragma once

#include <memory>

#include "huysync/source/desktop_volume.hpp"
#include "huysync/source/latency_reporter.hpp"
#include "huysync/source/loopback.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::pipewire {

class Session;  // one connection to the PipeWire daemon

Result<std::shared_ptr<Session>> connect(util::Clock& clock);
std::unique_ptr<source::LoopbackProvider> make_loopback(std::shared_ptr<Session> session);
// The loopback made by make_loopback() also reports the lip-sync figure on its sink; this is that side.
source::LatencyReporter* latency_reporter(source::LoopbackProvider& loopback);
// ... and keeps the sink's volume and the group's equal; this is that side.
source::DesktopVolume* desktop_volume(source::LoopbackProvider& loopback);

}  // namespace huysync::backends::pipewire
