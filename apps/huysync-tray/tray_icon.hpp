// huysync-tray's icon: the mark of the brand boards (two pendulum clocks on one beam) drawn into ARGB32
// pixels for StatusNotifierItem's IconPixmap, the bobs in the colour of how in sync the zone is: green, amber
// or red, grey when idle or not connected. Pure and unit-tested. Thread-safety: none needed. Not
// real-time safe.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace huysync::tray {

enum class SyncLevel : std::uint8_t { kIdle, kInSync, kDrifting, kOut, kBrand };

// From the daemon's group.sync.verdict ("in_sync", "acceptable", "out_of_sync"); anything else is idle.
SyncLevel sync_level(std::string_view verdict, bool connected);

// `size` x `size` pixels, row by row, each four bytes A, R, G, B: the byte order IconPixmap asks for
// (ARGB32 in network byte order). The beam and the rods in a light grey that reads on dark and light panels.
std::vector<std::uint8_t> icon_argb(int size, SyncLevel level);

}  // namespace huysync::tray
