// Speaker roles and group layouts: names for combinations of matrix and crossover.
//   role     matrix                      crossover
//   full     stereo                      high-pass at the crossover frequency if the layout has a sub
//   left     the source's left, both     as full
//   right    the source's right, both    as full
//   centre   (L+R)/2 on both sides       as full
//   sub      (L+R)/2 on both sides       low-pass at the crossover frequency, no high-pass
//   layout       roles, in the order of the group
//   stereo       every output full
//   party        every output centre
//   pair         left, right, left, right, ...
//   stereo_sub   one output sub, the others full and high-passed
//   pair_sub     one output sub, the others left, right, ... and high-passed
// Contract: a role is not stored; it is read back from the matrix and crossover an output has, so it can
// never disagree with what plays. Balance and polarity are not part of a role.
// Thread-safety: pure functions. Not real-time safe (layout_roles allocates).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "huysync/dsp/crossover.hpp"
#include "huysync/dsp/mix_matrix.hpp"

namespace huysync::dsp {

enum class SpeakerRole : std::uint8_t { kFull, kLeft, kRight, kCentre, kSub };
enum class Layout : std::uint8_t { kStereo, kParty, kPair, kStereoSub, kPairSub };

inline constexpr float kDefaultCrossoverHz = 100.0F;

std::string_view to_string(SpeakerRole r) noexcept;
std::optional<SpeakerRole> speaker_role_from_string(std::string_view s) noexcept;
std::string_view to_string(Layout l) noexcept;
std::optional<Layout> layout_from_string(std::string_view s) noexcept;
[[nodiscard]] bool has_sub(Layout l) noexcept;

struct RoleSettings {
  MixSettings mix;  // the four coefficients only; balance and polarity are the caller's
  CrossoverSettings crossover;
};

// What a role stands for. `with_sub`: a subwoofer plays below `crossover_hz`, so this output is high-passed.
RoleSettings role_settings(SpeakerRole role, float crossover_hz, bool with_sub) noexcept;
// The role an output's matrix and crossover amount to; nullopt for any other combination.
std::optional<SpeakerRole> role_of(const MixSettings& mix, const CrossoverSettings& crossover) noexcept;

// The role of each of `outputs` outputs. `sub` is the position of the subwoofer for the layouts that have
// one (clamped to the last output).
std::vector<SpeakerRole> layout_roles(Layout layout, std::size_t outputs, std::size_t sub);
// The layout a group with these roles (nullopt: no role) is in; nullopt when it is none of them. Where
// two layouts give the same roles, the earlier one in the table above is named.
std::optional<Layout> layout_of(std::span<const std::optional<SpeakerRole>> roles);

}  // namespace huysync::dsp
