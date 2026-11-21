#include "ui_layout_map.hpp"

#include <array>
#include <map>

namespace huysync::ctl {
namespace {

struct Spot {
  int row;
  int col;
  const char* label;
};

const std::map<std::string, Spot>& spots() {
  static const std::map<std::string, Spot> s{{"front_left", {0, 0, "FL"}},  {"front_centre", {0, 2, "C"}},
                                             {"front_right", {0, 4, "FR"}}, {"sub", {0, 3, "Sub"}},
                                             {"rear_left", {2, 0, "RL"}},   {"rear_right", {2, 4, "RR"}},
                                             {"left", {0, 0, "L"}},         {"right", {0, 4, "R"}},
                                             {"centre", {0, 2, "M"}},       {"full", {0, 1, "LR"}}};
  return s;
}

}  // namespace

std::vector<std::string> layout_map(const std::vector<std::string>& roles) {
  constexpr int kCell = 6;
  std::array<std::array<std::map<std::string, int>, 5>, 3> grid{};
  for (const auto& r : roles) {
    const auto it = spots().find(r);
    if (it != spots().end())
      ++grid[static_cast<std::size_t>(it->second.row)][static_cast<std::size_t>(it->second.col)]
            [it->second.label];
  }
  std::vector<std::string> out;
  for (std::size_t row = 0; row < 3; ++row) {
    std::string line;
    for (std::size_t col = 0; col < 5; ++col) {
      std::string cell = row == 1 && col == 2 ? "you" : "";
      for (const auto& [label, n] : grid[row][col]) {
        if (!cell.empty()) cell += "+";
        cell += n > 1 ? label + "x" + std::to_string(n) : label;
      }
      cell.resize(std::max<std::size_t>(cell.size(), kCell), ' ');
      line += cell;
    }
    while (!line.empty() && line.back() == ' ') line.pop_back();
    out.push_back(line);
  }
  return out;
}

}  // namespace huysync::ctl
