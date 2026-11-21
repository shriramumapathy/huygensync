#include "huysync/api/codec_governor.hpp"

#include <algorithm>
#include <array>

namespace huysync::api {
namespace {

using device::Codec;

// Best sound first. Not the same order as the bitrate: AAC sounds better than SBC at a lower rate.
constexpr std::array<Codec, 5> kQuality{Codec::kLdac, Codec::kAptxHd, Codec::kAac, Codec::kAptx, Codec::kSbc};
constexpr int kLowRateKbps = 350;  // a weak or struggling link plays one of these (AAC, SBC)

bool offers(const CodecSpeaker& s, Codec c) {
  return std::find(s.offered.begin(), s.offered.end(), c) != s.offered.end();
}

// The best codec the speaker offers at or under `max_kbps`; nullopt when none.
std::optional<Codec> best_under(const CodecSpeaker& s, int max_kbps) {
  for (const auto c : kQuality) {
    if (offers(s, c) && codec_kbps(c) <= max_kbps) return c;
  }
  return std::nullopt;
}

}  // namespace

int codec_kbps(Codec c) noexcept {
  switch (c) {
    case Codec::kSbc:
      return 345;
    case Codec::kAac:
      return 256;
    case Codec::kAptx:
      return 384;
    case Codec::kAptxHd:
      return 576;
    case Codec::kLdac:
      return 660;
    case Codec::kOther:
      return 345;
  }
  return 345;
}

std::vector<CodecPick> plan_codecs(const std::vector<CodecSpeaker>& speakers, int budget_kbps) {
  std::vector<CodecPick> picks;
  std::vector<const CodecSpeaker*> who;
  for (const auto& s : speakers) {
    if (s.offered.empty()) continue;
    const bool weak = s.rssi && *s.rssi < kWeakLinkDbm;
    std::optional<Codec> c;
    std::string why;
    if (s.struggling || weak) {
      c = best_under(s, kLowRateKbps);
      why = s.struggling ? "keeps dropping out: a lighter codec" : "weak signal: a lighter codec";
    }
    if (!c) {
      c = best_under(s, 100000);
      why = "the best it offers";
    }
    if (!c) continue;  // offers only codecs we have no name for
    picks.push_back({s.id, *c, why});
    who.push_back(&s);
  }
  // Fit the group into the budget: step the costliest speaker to its next cheaper codec, best sound first.
  const auto total = [&] {
    int sum = 0;
    for (const auto& p : picks) sum += codec_kbps(p.codec);
    return sum;
  };
  while (total() > budget_kbps) {
    std::size_t worst = picks.size();
    std::optional<Codec> cheaper;
    for (std::size_t i = 0; i < picks.size(); ++i) {
      const auto next = best_under(*who[i], codec_kbps(picks[i].codec) - 1);
      if (!next) continue;
      if (worst == picks.size() || codec_kbps(picks[i].codec) > codec_kbps(picks[worst].codec)) {
        worst = i;
        cheaper = next;
      }
    }
    if (worst == picks.size()) break;  // nothing can go lower: the group stays over the budget
    picks[worst].codec = *cheaper;
    picks[worst].reason = std::to_string(picks.size()) + " speakers share the radio: a lighter codec";
  }
  return picks;
}

void CodecGovernor::observe(const DeviceId& id, bool poor, TimePoint now) {
  if (!poor) {
    poor_since_.erase(id);
  } else {
    poor_since_.try_emplace(id, now);
  }
}

bool CodecGovernor::struggling(const DeviceId& id, TimePoint now) const {
  const auto it = poor_since_.find(id);
  return it != poor_since_.end() && now - it->second >= config_.struggle_for;
}

std::vector<CodecPick> CodecGovernor::decide(const std::vector<CodecSpeaker>& speakers,
                                             bool membership_changed, bool calibrating, TimePoint now) const {
  if (calibrating) return {};
  std::vector<CodecSpeaker> marked = speakers;
  for (auto& s : marked) s.struggling = s.struggling || struggling(s.id, now);
  std::vector<CodecPick> out;
  for (const auto& p : plan_codecs(marked, config_.budget_kbps)) {
    const auto s =
        std::find_if(marked.begin(), marked.end(), [&](const CodecSpeaker& x) { return x.id == p.id; });
    if (s == marked.end() || s->current == p.codec) continue;
    if (const auto last = last_switch_.find(p.id);
        last != last_switch_.end() && now - last->second < config_.min_between)
      continue;
    // A speaker that struggles may step down at any time; anything else waits for the group to change.
    const bool lighter = s->current && codec_kbps(p.codec) < codec_kbps(*s->current);
    if (membership_changed || (s->struggling && lighter)) out.push_back(p);
  }
  return out;
}

void CodecGovernor::switched(const DeviceId& id, TimePoint now) {
  last_switch_[id] = now;
  poor_since_.erase(id);
}

void CodecGovernor::forget(const DeviceId& id) {
  poor_since_.erase(id);
  last_switch_.erase(id);
}

}  // namespace huysync::api
