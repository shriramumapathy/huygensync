// Pure part of the "headphones as their own output" check: reads an HDA codec's description (the text of
// /proc/asound/cardN/codec#M) and says whether its headphone jack can be fed by a DAC of its own, which is
// what the kernel's generic HDA driver needs to give the jack a separate PCM (its "indep_hp" hint).
// Nothing here names a vendor or a model: it follows the codec's own wiring (pins, mixers, selectors,
// DACs), so it answers the same way for Realtek, Conexant, Cirrus, IDT or any other codec the generic
// driver handles.
// Thread-safety: free functions on values. Not real-time safe.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace huysync::backends::linux_ownership {

struct HdaNode {
  enum class Type : std::uint8_t { kDac, kPin, kMixer, kSelector, kOther };
  int nid = 0;
  Type type = Type::kOther;
  std::string pin_device;  // for a pin: "Speaker", "HP Out", "Line Out", "Mic", ... ("" otherwise)
  bool pin_used = false;   // for a pin: its default configuration says something is connected
  std::vector<int> connections;
};

// Every node of one codec, as the kernel describes it. Lines it does not know are skipped; an empty or
// garbled text gives no nodes.
std::vector<HdaNode> parse_hda_codec(std::string_view text);

// True if some headphone pin can reach a DAC while every speaker and line-out pin can still reach another
// one: the jack can then play its own stream. False when the jack and the speakers share their only DAC,
// or when the codec has no headphone jack or no speaker.
bool can_play_headphones_separately(const std::vector<HdaNode>& nodes);

// What a card can do, for people and for the API ("needs_setup", "ready", "not_possible").
enum class HeadphoneSplit : std::uint8_t { kNotPossible, kNeedsSetup, kReady };
std::string_view to_string(HeadphoneSplit s) noexcept;
// From the card's codec texts and its playback PCM names: ready when the kernel already made the jack's
// own PCM (named "... Alt Analog" by the generic driver).
HeadphoneSplit headphone_split(const std::vector<std::string>& codec_texts,
                               const std::vector<std::string>& playback_pcm_names);

// One codec of one card, as `huysyncd --headphones` reports it to scripts/setup_independent_headphones.sh.
struct CodecReport {
  std::string card;     // card index
  std::string address;  // codec address on the card's HDA link ("0" for codec#0)
  bool can_split = false;
};
}  // namespace huysync::backends::linux_ownership

namespace huysync::config {
class FileSystem;
}

namespace huysync::backends::linux_ownership {
// Reads every card's codec descriptions under `asound` (the card list, then cardN/codec#M). Only reads.
std::vector<CodecReport> scan_codecs(config::FileSystem& fs, const std::filesystem::path& asound);
// Each card's answer, from the same files and its playback PCMs' names.
std::vector<std::pair<std::string, HeadphoneSplit>> scan_cards(config::FileSystem& fs,
                                                               const std::filesystem::path& asound);
}  // namespace huysync::backends::linux_ownership
