// Reading the codec descriptions and PCM names of every card, through the FileSystem abstraction so it is
// tested against files in memory. Only reads.
#include <utility>

#include "huysync/config/filesystem.hpp"

#include "hda_logic.hpp"
#include "takeover_logic.hpp"

namespace huysync::backends::linux_ownership {

namespace {

constexpr int kMaxCodecs = 4;  // codec addresses on one HDA link
constexpr int kMaxPcms = 32;

std::vector<std::string> cards(config::FileSystem& fs, const std::filesystem::path& asound) {
  const auto text = fs.read(asound / "cards");
  return text ? parse_card_list(*text) : std::vector<std::string>{};
}

// "name: ALC236 Analog" from a PCM's info file.
std::vector<std::string> playback_names(config::FileSystem& fs, const std::filesystem::path& dir) {
  std::vector<std::string> names;
  for (int n = 0; n < kMaxPcms; ++n) {
    const auto info = fs.read(dir / ("pcm" + std::to_string(n) + "p") / "info");
    if (!info) continue;
    const auto at = info->find("\nname: ");
    if (at == std::string::npos) continue;
    const auto start = at + 7;
    const auto end = info->find('\n', start);
    names.push_back(info->substr(start, end == std::string::npos ? std::string::npos : end - start));
  }
  return names;
}

}  // namespace

std::vector<CodecReport> scan_codecs(config::FileSystem& fs, const std::filesystem::path& asound) {
  std::vector<CodecReport> out;
  for (const auto& card : cards(fs, asound)) {
    for (int m = 0; m < kMaxCodecs; ++m) {
      const auto text = fs.read(asound / ("card" + card) / ("codec#" + std::to_string(m)));
      if (!text) continue;
      out.push_back({card, std::to_string(m), can_play_headphones_separately(parse_hda_codec(*text))});
    }
  }
  return out;
}

std::vector<std::pair<std::string, HeadphoneSplit>> scan_cards(config::FileSystem& fs,
                                                               const std::filesystem::path& asound) {
  std::vector<std::pair<std::string, HeadphoneSplit>> out;
  for (const auto& card : cards(fs, asound)) {
    const auto dir = asound / ("card" + card);
    std::vector<std::string> codecs;
    for (int m = 0; m < kMaxCodecs; ++m) {
      if (auto t = fs.read(dir / ("codec#" + std::to_string(m)))) codecs.push_back(std::move(*t));
    }
    if (codecs.empty()) continue;  // not an HDA card
    out.emplace_back(card, headphone_split(codecs, playback_names(fs, dir)));
  }
  return out;
}

}  // namespace huysync::backends::linux_ownership
