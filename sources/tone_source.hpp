// ToneSource: a built-in test tone (or silence) at the internal rate, pulled. Useful for checking a group
// without any other source.
#pragma once

#include "huysync/source/audio_source.hpp"

namespace huysync::sources {

class ToneSource final : public source::AudioSource {
 public:
  ToneSource(double frequency_hz, float amplitude);
  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;

 private:
  source::SourceInfo info_;
  double frequency_;
  float amplitude_;
  double phase_ = 0.0;
};

}  // namespace huysync::sources
