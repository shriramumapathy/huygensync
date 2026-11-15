#include "huysync/dsp/eq_presets.hpp"

#include <array>
#include <initializer_list>

namespace huysync::dsp {
namespace {

EqSettings bands(std::initializer_list<EqBand> list) noexcept {
  EqSettings s;
  std::size_t i = 0;
  for (const auto& b : list) s.bands[i++] = b;
  return s;
}

constexpr BandType kPeak = BandType::kPeaking;
constexpr BandType kLow = BandType::kLowShelf;
constexpr BandType kHigh = BandType::kHighShelf;

}  // namespace

std::span<const EqPreset> eq_presets() noexcept {
  static const std::array<EqPreset, 9> presets{{
      {"flat", "no change", {}},
      {"bass_boost", "more low end", bands({{true, kLow, 100.0F, 0.707F, 6.0F}})},
      {"bass_cut", "less boom, for a speaker in a corner", bands({{true, kLow, 150.0F, 0.707F, -6.0F}})},
      {"treble_boost", "more air", bands({{true, kHigh, 8000.0F, 0.707F, 5.0F}})},
      {"warm", "fuller and softer",
       bands({{true, kLow, 200.0F, 0.707F, 3.0F}, {true, kHigh, 6000.0F, 0.707F, -3.0F}})},
      {"bright", "clearer and leaner",
       bands({{true, kLow, 200.0F, 0.707F, -2.0F}, {true, kHigh, 5000.0F, 0.707F, 4.0F}})},
      {"vocal", "voices forward",
       bands({{true, kLow, 120.0F, 0.707F, -3.0F},
              {true, kPeak, 2500.0F, 1.0F, 4.0F},
              {true, kHigh, 10000.0F, 0.707F, -1.0F}})},
      {"loudness", "lows and highs up, for quiet listening",
       bands({{true, kLow, 80.0F, 0.707F, 7.0F}, {true, kHigh, 10000.0F, 0.707F, 5.0F}})},
      {"small_speaker", "no deep bass it cannot play, a little body instead",
       bands({{true, BandType::kHighPass, 70.0F, 0.707F, 0.0F}, {true, kPeak, 160.0F, 1.0F, 3.0F}})},
  }};
  return presets;
}

const EqPreset* find_eq_preset(std::string_view name) noexcept {
  for (const auto& p : eq_presets()) {
    if (p.name == name) return &p;
  }
  return nullptr;
}

const EqPreset* eq_preset_of(const EqSettings& s) noexcept {
  for (const auto& p : eq_presets()) {
    if (p.settings == s) return &p;
  }
  return nullptr;
}

}  // namespace huysync::dsp
