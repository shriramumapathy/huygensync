// Built instead of card_mixer.cpp when ALSA's headers are not installed: the mixer step is skipped.
#include "card_mixer.hpp"

namespace huysync::backends::linux_ownership {

bool card_mixer_available() noexcept { return false; }

Result<std::vector<MixerElement>> read_card_mixer(const std::string& /*card*/) {
  return Error{ErrorCode::kUnavailable, "built without ALSA"};
}

Status write_card_mixer(const std::string& /*card*/, const std::vector<MixerSetting>& /*settings*/) {
  return Error{ErrorCode::kUnavailable, "built without ALSA"};
}

}  // namespace huysync::backends::linux_ownership
