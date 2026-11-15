#include "huysync/dsp/layout.hpp"

#include <algorithm>

namespace huysync::dsp {
namespace {

constexpr SpeakerRole kRoles[] = {SpeakerRole::kFull, SpeakerRole::kLeft, SpeakerRole::kRight,
                                  SpeakerRole::kCentre, SpeakerRole::kSub};
constexpr Layout kLayouts[] = {Layout::kStereo, Layout::kParty, Layout::kPair, Layout::kStereoSub,
                               Layout::kPairSub};

RouteMode route_for(SpeakerRole role) noexcept {
  switch (role) {
    case SpeakerRole::kLeft:
      return RouteMode::kLeft;
    case SpeakerRole::kRight:
      return RouteMode::kRight;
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
  }
  return "stereo";
}

std::optional<Layout> layout_from_string(std::string_view s) noexcept {
  for (const auto l : kLayouts) {
    if (to_string(l) == s) return l;
  }
  return std::nullopt;
}

bool has_sub(Layout l) noexcept { return l == Layout::kStereoSub || l == Layout::kPairSub; }

RoleSettings role_settings(SpeakerRole role, float crossover_hz, bool with_sub) noexcept {
  RoleSettings r;
  r.mix = mix_preset(route_for(role));
  if (role == SpeakerRole::kSub) {
    r.crossover.low_pass_hz = crossover_hz;
  } else if (with_sub) {
    r.crossover.high_pass_hz = crossover_hz;
  }
  return r;
}

std::optional<SpeakerRole> role_of(const MixSettings& mix, const CrossoverSettings& crossover) noexcept {
  const auto route = route_of(mix);
  if (!route) return std::nullopt;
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
  for (std::size_t i = 0; i < outputs; ++i) {
    if (i == sub_at) {
      roles[i] = SpeakerRole::kSub;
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
