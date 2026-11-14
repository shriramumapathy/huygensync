// ClickSource: a short tick repeated at a fixed period, at the internal rate, pulled. A tick has a sharp
// start, so two outputs that are apart are heard as two ticks: this is the signal for setting an output's
// lag by ear ('huysyncctl tune'). A period longer than twice the lag leaves no doubt which output is late.
// Thread-safety: read() from one thread. Not real-time safe to construct; read() allocates nothing.
#pragma once

#include <cstdint>

#include "huysync/source/audio_source.hpp"

namespace huysync::sources {

class ClickSource final : public source::AudioSource {
 public:
  ClickSource(Duration period, float amplitude);
  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;

 private:
  source::SourceInfo info_;
  std::int64_t period_frames_;
  float amplitude_;
  std::int64_t position_ = 0;  // frames since the start of the current tick
};

}  // namespace huysync::sources
