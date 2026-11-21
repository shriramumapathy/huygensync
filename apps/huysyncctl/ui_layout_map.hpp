// Where the speakers stand (P26), for the terminal: three rows seen from above, the screen at the top and
// "you" in the middle. Each place shows its short name (FL, C, FR, RL, RR, Sub; L, R and LR for the plain
// roles), with a count when several outputs share it. Unknown roles are left out.
// Thread-safety: a pure function.
#pragma once

#include <string>
#include <vector>

namespace huysync::ctl {

std::vector<std::string> layout_map(const std::vector<std::string>& roles);

}  // namespace huysync::ctl
