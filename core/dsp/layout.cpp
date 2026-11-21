#include "huysync/dsp/layout.hpp"

#include <algorithm>

namespace huysync::dsp {
namespace {

constexpr SpeakerRole kRoles[] = {
    SpeakerRole::kFull,     SpeakerRole::kLeft,      SpeakerRole::kRight,      SpeakerRole::kCentre,
    SpeakerRole::kSub,      SpeakerRole::kFrontLeft, SpeakerRole::kFrontRight, SpeakerRole::kFrontCentre,
    SpeakerRole::kRearLeft, SpeakerRole::kRearRight};
constexpr Layout kLayouts[] = {Layout::kStereo,    Layout::kParty,   Layout::kPair,
                               Layout::kStereoSub, Layout::kPairSub, Layout::k30,
                               Layout::k31,        Layout::k50,      Layout::k51};

bool surround(Layout l) noexcept {
  return l == Layout::k30 || l == Layout::k31 || l == Layout::k50 || l == Layout::k51;
}

UpmixPart part_for(SpeakerRole role) noexcept {
  switch (role) {
    case SpeakerRole::kFrontLeft:
    case SpeakerRole::kFrontRight:
      return UpmixPart::kFront;
    case SpeakerRole::kFrontCentre:
      return UpmixPart::kCentre;
    case SpeakerRole::kRearLeft:
    case SpeakerRole::kRearRight:
      return UpmixPart::kRear;
    default:
      return UpmixPart::kNone;
  }
}

RouteMode route_for(SpeakerRole role) noexcept {
  switch (role) {
    case SpeakerRole::kLeft:
    case SpeakerRole::kFrontLeft:
    case SpeakerRole::kRearLeft:
      return RouteMode::kLeft;
    case SpeakerRole::kRight:
    case SpeakerRole::kFrontRight:
    case SpeakerRole::kRearRight:
      return RouteMode::kRight;
    case SpeakerRole::kFrontCentre:  // both sides play the same centre already
    case SpeakerRole::kCentre:
    case SpeakerRole::kSub:
      return RouteMode::kMono;
    case SpeakerRole::kFull:
      break;
  }
  return RouteMode::kStereo;
}

}  // namespace

std::string_view to_string(SpeakerRole r) noexcept {
  switch (r) {
    case SpeakerRole::kFull:
      return "full";
    case SpeakerRole::kLeft:
      return "left";
    case SpeakerRole::kRight:
      return "right";
    case SpeakerRole::kCentre:
      return "centre";
    case SpeakerRole::kSub:
      return "sub";
    case SpeakerRole::kFrontLeft:
      return "front_left";
    case SpeakerRole::kFrontRight:
      return "front_right";
    case SpeakerRole::kFrontCentre:
      return "front_centre";
    case SpeakerRole::kRearLeft:
      return "rear_left";
    case SpeakerRole::kRearRight:
      return "rear_right";
  }
  return "full";
}

std::optional<SpeakerRole> speaker_role_from_string(std::string_view s) noexcept {
  for (const auto r : kRoles) {
    if (to_string(r) == s) return r;
  }
  return std::nullopt;
}

std::string_view to_string(Layout l) noexcept {
  switch (l) {
    case Layout::kStereo:
      return "stereo";
    case Layout::kParty:
      return "party";
    case Layout::kPair:
      return "pair";
    case Layout::kStereoSub:
      return "stereo_sub";
    case Layout::kPairSub:
      return "pair_sub";
    case Layout::k30:
      return "3.0";
    case Layout::k31:
      return "3.1";
    case Layout::k50:
      return "5.0";
    case Layout::k51:
      return "5.1";
  }
  return "stereo";
}

std::optional<Layout> layout_from_string(std::string_view s) noexcept {
  for (const auto l : kLayouts) {
    if (to_string(l) == s) return l;
  }
  return std::nullopt;
}

bool has_sub(Layout l) noexcept {
  return l == Layout::kStereoSub || l == Layout::kPairSub || l == Layout::k31 || l == Layout::k51;
}

std::size_t min_outputs(Layout l) noexcept {
  switch (l) {
    case Layout::k30:
      return 3;
    case Layout::k31:
      return 4;
    case Layout::k50:
      return 5;
    case Layout::k51:
      return 6;
    default:
      return 0;  // the others suit any group, even an empty one
  }
}

std::vector<std::string_view> role_names() {
  std::vector<std::string_view> out;
  for (const auto r : kRoles) out.push_back(to_string(r));
  return out;
}

std::vector<std::string_view> layout_names() {
  std::vector<std::string_view> out;
  for (const auto l : kLayouts) out.push_back(to_string(l));
  return out;
}

RoleSettings role_settings(SpeakerRole role, float crossover_hz, bool with_sub) noexcept {
  RoleSettings r;
  r.mix = mix_preset(route_for(role));
  r.upmix.part = part_for(role);
  if (role == SpeakerRole::kSub) {
    r.crossover.low_pass_hz = crossover_hz;
  } else if (with_sub) {
    r.crossover.high_pass_hz = crossover_hz;
  }
  return r;
}

std::optional<SpeakerRole> role_of(const MixSettings& mix, const CrossoverSettings& crossover,
                                   const UpmixSettings& upmix) noexcept {
  const auto route = route_of(mix);
  if (!route) return std::nullopt;
  if (upmix.part != UpmixPart::kNone) {
    if (crossover.low_pass_hz > 0.0F) return std::nullopt;
    for (const auto r : kRoles) {
      if (part_for(r) == upmix.part && route_for(r) == *route) return r;
    }
    return std::nullopt;
  }
  if (crossover.low_pass_hz > 0.0F) {
    if (*route == RouteMode::kMono && crossover.high_pass_hz == 0.0F) return SpeakerRole::kSub;
    return std::nullopt;
  }
  switch (*route) {
    case RouteMode::kStereo:
      return SpeakerRole::kFull;
    case RouteMode::kLeft:
      return SpeakerRole::kLeft;
    case RouteMode::kRight:
      return SpeakerRole::kRight;
    case RouteMode::kMono:
      return SpeakerRole::kCentre;
  }
  return std::nullopt;
}

std::vector<SpeakerRole> layout_roles(Layout layout, std::size_t outputs, std::size_t sub) {
  std::vector<SpeakerRole> roles(outputs, SpeakerRole::kFull);
  if (outputs == 0) return roles;
  const bool pair = layout == Layout::kPair || layout == Layout::kPairSub;
  const std::size_t sub_at = has_sub(layout) ? std::min(sub, outputs - 1) : outputs;
  std::size_t side = 0;
  // Surround: the front three, then the two rears for 5.x; any more repeat the last pair.
  static constexpr SpeakerRole kFive[] = {SpeakerRole::kFrontLeft, SpeakerRole::kFrontRight,
                                          SpeakerRole::kFrontCentre, SpeakerRole::kRearLeft,
                                          SpeakerRole::kRearRight};
  const bool five = layout == Layout::k50 || layout == Layout::k51;
  std::size_t placed = 0;
  for (std::size_t i = 0; i < outputs; ++i) {
    if (i == sub_at) {
      roles[i] = SpeakerRole::kSub;
    } else if (surround(layout)) {
      const std::size_t n = five ? 5 : 3;
      if (placed < n) {
        roles[i] = kFive[placed];
      } else {  // more outputs than places: another pair, left then right (rears for 5.x, fronts for 3.x)
        const bool left = (placed - n) % 2 == 0;
        roles[i] = five ? (left ? SpeakerRole::kRearLeft : SpeakerRole::kRearRight)
                        : (left ? SpeakerRole::kFrontLeft : SpeakerRole::kFrontRight);
      }
      ++placed;
    } else if (layout == Layout::kParty) {
      roles[i] = SpeakerRole::kCentre;
    } else if (pair) {
      roles[i] = side++ % 2 == 0 ? SpeakerRole::kLeft : SpeakerRole::kRight;
    }
  }
  return roles;
}

std::optional<Layout> layout_of(std::span<const std::optional<SpeakerRole>> roles) {
  for (const auto layout : kLayouts) {
    const std::size_t places = has_sub(layout) ? roles.size() : 1;
    for (std::size_t sub = 0; sub < places; ++sub) {
      const auto expected = layout_roles(layout, roles.size(), sub);
      if (std::equal(roles.begin(), roles.end(), expected.begin(), expected.end(),
                     [](const auto& have, SpeakerRole want) { return have == want; })) {
        return layout;
      }
    }
  }
  return std::nullopt;
}

}  // namespace huysync::dsp
