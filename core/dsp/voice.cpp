#include "huysync/dsp/voice.hpp"

#include <algorithm>
#include <cmath>

namespace huysync::dsp {

Status validate(const VoiceSettings& s) {
  if (!(s.amount >= 0.0 && s.amount <= 1.0))
    return Error{ErrorCode::kOutOfRange, "amount must be within 0..1"};
  return ok_status();
}

VoiceProcessor::VoiceProcessor(double rate, std::size_t max_frames)
    : presence_(rate), side_(max_frames, 0.0F), glide_(1.0 - std::exp(-1.0 / (0.005 * rate))) {}

void VoiceProcessor::set(const VoiceSettings& s) noexcept {
  s_ = s;
  EqSettings eq;
  if (s.dialogue && s.amount > 0.0) {
    eq.bands[0] = EqBand{true, BandType::kPeaking, static_cast<float>(kPresenceHz), 0.8F,
                         static_cast<float>(kMaxPresenceDb * s.amount)};
  }
  presence_.set(eq);
  side_target_ = s.dialogue ? std::pow(10.0, -kMaxSideCutDb * s.amount / 20.0) : 1.0;
}

void VoiceProcessor::process(std::span<float> stereo) noexcept {
  const std::size_t frames = std::min(stereo.size() / 2, side_.size());
  const bool gliding = std::abs(side_gain_ - side_target_) > 1e-6;
  if (!s_.dialogue && !s_.mono && !gliding && !presence_.active()) return;  // bit-exact when off
  if (s_.dialogue || gliding || presence_.active()) {
    // Split into mid (on both channels, so the stereo EQ filters it) and side; filter; put back together.
    for (std::size_t i = 0; i < frames; ++i) {
      const float l = stereo[2 * i];
      const float r = stereo[2 * i + 1];
      const float mid = 0.5F * (l + r);
      side_[i] = 0.5F * (l - r);
      stereo[2 * i] = mid;
      stereo[2 * i + 1] = mid;
    }
    presence_.process(stereo.first(frames * 2));
    for (std::size_t i = 0; i < frames; ++i) {
      side_gain_ += (side_target_ - side_gain_) * glide_;
      const float mid = stereo[2 * i];
      const auto side = static_cast<float>(side_[i] * side_gain_);
      stereo[2 * i] = mid + side;
      stereo[2 * i + 1] = mid - side;
    }
    if (!gliding && !s_.dialogue) side_gain_ = side_target_;
  }
  if (s_.mono) {
    for (std::size_t i = 0; i < frames; ++i) {
      const float m = 0.5F * (stereo[2 * i] + stereo[2 * i + 1]);
      stereo[2 * i] = m;
      stereo[2 * i + 1] = m;
    }
  }
}

}  // namespace huysync::dsp
