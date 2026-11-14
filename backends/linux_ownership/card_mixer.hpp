// CardMixer: reads and sets the mixer controls of one sound card through ALSA's simple mixer interface.
// The mixer is separate from the card's audio streams, so it works whoever holds the card.
// NOT VERIFIED: written without running it against a sound card.
// Thread-safety: none; the platform serialises calls. Not real-time safe.
#pragma once

#include <string>
#include <vector>

#include "huysync/util/result.hpp"

#include "mixer_logic.hpp"

namespace huysync::backends::linux_ownership {

// False when the daemon was built without ALSA; the functions below then fail with kUnavailable.
bool card_mixer_available() noexcept;

// Every element of card `card` (an index) that has a switch or a volume.
Result<std::vector<MixerElement>> read_card_mixer(const std::string& card);
// Sets each control in `settings`, clamped to its range. Controls the card does not have are skipped.
Status write_card_mixer(const std::string& card, const std::vector<MixerSetting>& settings);

}  // namespace huysync::backends::linux_ownership
