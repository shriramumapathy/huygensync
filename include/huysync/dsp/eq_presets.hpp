// Named equaliser curves that ship with the program.
// Contract: every preset passes validate(); "flat" has no bands. The list and its order are fixed.
// Thread-safety: the table is built once and never changes. Not real-time safe.
#pragma once

#include <optional>
#include <span>
#include <string_view>

#include "huysync/dsp/biquad_eq.hpp"

namespace huysync::dsp {

struct EqPreset {
  std::string_view name;
  std::string_view about;
  EqSettings settings;
};

std::span<const EqPreset> eq_presets() noexcept;
const EqPreset* find_eq_preset(std::string_view name) noexcept;
// The preset whose bands `s` has exactly; nullptr for anything else.
const EqPreset* eq_preset_of(const EqSettings& s) noexcept;

}  // namespace huysync::dsp
