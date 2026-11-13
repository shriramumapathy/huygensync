// PipeWire as an input only. HuygenSync never plays through a sound server (architecture section 8,
// "Why no sound server in the output path"); this file only lets other applications play *to* HuygenSync:
//   loopback:  a virtual sink named "HuygenSync" that any application can play to, captured through its
//              monitor as the system-audio source.
// UNVERIFIED: compiled only; never run against a live PipeWire here.
// Thread-safety: as the interfaces. PipeWire calls are made under the thread-loop lock; the process
// callback only touches a lock-free ring.
#pragma once

#include <memory>

#include "huysync/source/loopback.hpp"
#include "huysync/util/clock.hpp"

namespace huysync::backends::pipewire {

class Session;  // one connection to the PipeWire daemon

Result<std::shared_ptr<Session>> connect(util::Clock& clock);
std::unique_ptr<source::LoopbackProvider> make_loopback(std::shared_ptr<Session> session);

}  // namespace huysync::backends::pipewire
