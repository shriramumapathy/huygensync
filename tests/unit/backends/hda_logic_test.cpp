#include "linux_ownership/hda_logic.hpp"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "huysync/config/filesystem.hpp"

using namespace huysync::backends::linux_ownership;

namespace {

// tests/data/hda: one codec description read from a real laptop (Realtek ALC236, 2026-11-24) and
// synthetic layouts, each saying so on its first line, for wiring no machine here has.
std::string codec(const char* name) {
  std::ifstream f(std::string(HUYSYNC_SOURCE_DIR) + "/tests/data/hda/" + name);
  std::stringstream s;
  s << f.rdbuf();
  REQUIRE(!s.str().empty());
  return s.str();
}

const HdaNode* node(const std::vector<HdaNode>& nodes, int nid) {
  for (const auto& n : nodes)
    if (n.nid == nid) return &n;
  return nullptr;
}

}  // namespace

TEST_CASE("hda_01_a_codec_description_is_read_into_its_wiring", "[backends][hda]") {
  const auto nodes = parse_hda_codec(codec("realtek_alc236.txt"));
  REQUIRE(nodes.size() == 35);
  REQUIRE(node(nodes, 0x02)->type == HdaNode::Type::kDac);
  const auto* speaker = node(nodes, 0x14);
  REQUIRE(speaker->type == HdaNode::Type::kPin);
  REQUIRE(speaker->pin_device == "Speaker");
  REQUIRE(speaker->pin_used);
  REQUIRE(speaker->connections == std::vector<int>{0x02});
  const auto* hp = node(nodes, 0x21);
  REQUIRE(hp->pin_device == "HP Out");
  REQUIRE(hp->connections == std::vector<int>{0x02, 0x03});  // "0x02 0x03*": the * is the current one
  REQUIRE_FALSE(node(nodes, 0x1b)->pin_used);                // [N/A]: nothing connected there
  REQUIRE(parse_hda_codec("").empty());
  REQUIRE(parse_hda_codec("Node zz [Pin Complex]\nNode 0x99\n").empty());
}

TEST_CASE("hda_02_a_headphone_jack_with_a_dac_of_its_own_can_play_separately", "[backends][hda]") {
  // The real laptop: the speaker pin only reaches DAC 0x02, the jack reaches 0x02 or 0x03.
  REQUIRE(can_play_headphones_separately(parse_hda_codec(codec("realtek_alc236.txt"))));
  // Through a mixer and a selector: the jack can take 0x11 while the speaker keeps 0x10. An unused
  // line-out ([N/A]) does not count.
  REQUIRE(can_play_headphones_separately(parse_hda_codec(codec("synthetic_through_mixers.txt"))));
}

TEST_CASE("hda_03_a_jack_that_shares_the_only_dac_cannot", "[backends][hda]") {
  REQUIRE_FALSE(can_play_headphones_separately(parse_hda_codec(codec("synthetic_single_dac.txt"))));
  // Two DACs, but the jack and the rear line-out can both only use the same one.
  REQUIRE_FALSE(can_play_headphones_separately(parse_hda_codec(codec("synthetic_desktop_lineout.txt"))));
  // No jack, no speaker.
  REQUIRE_FALSE(can_play_headphones_separately(parse_hda_codec(codec("synthetic_hdmi_only.txt"))));
}

TEST_CASE("hda_04_what_a_card_can_do_is_one_of_three_answers", "[backends][hda]") {
  const std::vector<std::string> alc236{codec("realtek_alc236.txt"), codec("synthetic_hdmi_only.txt")};
  REQUIRE(headphone_split(alc236, {"ALC236 Analog", "HDMI 0"}) == HeadphoneSplit::kNeedsSetup);
  // Once the kernel made the jack's own PCM.
  REQUIRE(headphone_split(alc236, {"ALC236 Analog", "ALC236 Alt Analog", "HDMI 0"}) ==
          HeadphoneSplit::kReady);
  REQUIRE(headphone_split({codec("synthetic_single_dac.txt")}, {"Analog"}) == HeadphoneSplit::kNotPossible);
  REQUIRE(headphone_split({}, {}) == HeadphoneSplit::kNotPossible);
  REQUIRE(to_string(HeadphoneSplit::kNeedsSetup) == "needs_setup");
}

TEST_CASE("hda_05_every_card_and_codec_is_read_from_proc_asound", "[backends][hda]") {
  // A copy of /proc/asound in a temporary directory: card 0 is the real laptop's (the ALC236 and its
  // HDMI codec at address 2), card 1 a USB card with no codec description.
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "huysync_hda_scan_test";
  fs::remove_all(root);
  auto files = huysync::config::make_std_filesystem();
  REQUIRE(files->create_directories(root / "card0" / "pcm0p").ok());
  REQUIRE(files->create_directories(root / "card1").ok());
  REQUIRE(files
              ->write(root / "cards",
                      " 0 [PCH            ]: HDA-Intel - HDA Intel PCH\n"
                      "                      HDA Intel PCH at 0x6001110000 irq 136\n"
                      " 1 [Device         ]: USB-Audio - USB Audio Device\n"
                      "                      Generic USB Audio Device at usb-1, full speed\n")
              .ok());
  REQUIRE(files->write(root / "card0" / "codec#0", codec("realtek_alc236.txt")).ok());
  REQUIRE(files->write(root / "card0" / "codec#2", codec("synthetic_hdmi_only.txt")).ok());
  REQUIRE(files
              ->write(root / "card0" / "pcm0p" / "info",
                      "card: 0\ndevice: 0\nid: ALC236 Analog\nname: ALC236 Analog\n")
              .ok());

  const auto codecs = scan_codecs(*files, root);
  REQUIRE(codecs.size() == 2);
  REQUIRE((codecs[0].card == "0" && codecs[0].address == "0" && codecs[0].can_split));
  REQUIRE((codecs[1].address == "2" && !codecs[1].can_split));
  const auto cards = scan_cards(*files, root);
  REQUIRE(cards.size() == 1);  // the USB card has no HDA codec: no answer for it
  REQUIRE(cards[0] == std::pair<std::string, HeadphoneSplit>{"0", HeadphoneSplit::kNeedsSetup});

  // After the setup the kernel adds the jack's own PCM: the card is ready.
  REQUIRE(files->create_directories(root / "card0" / "pcm2p").ok());
  REQUIRE(files
              ->write(root / "card0" / "pcm2p" / "info",
                      "card: 0\ndevice: 2\nid: ALC236 Alt Analog\nname: ALC236 Alt Analog\n")
              .ok());
  REQUIRE(scan_cards(*files, root)[0].second == HeadphoneSplit::kReady);
  fs::remove_all(root);
}
