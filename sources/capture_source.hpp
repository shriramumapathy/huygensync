// CaptureSource: a capture device (line-in, a USB turntable, an HDMI extractor, or system-audio loopback)
// as a live AudioSource. Float samples in the device's negotiated rate and channel count.
#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "huysync/device/capture_device.hpp"
#include "huysync/source/audio_source.hpp"

namespace huysync::sources {

class CaptureSource final : public source::AudioSource {
 public:
  // `kind` starts the source's name ("capture:<device>", "loopback:<zone>"), which says what it is.
  static Result<std::unique_ptr<CaptureSource>> open(std::unique_ptr<device::CaptureDevice> device,
                                                     std::string_view kind = "capture");
  ~CaptureSource() override;
  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;

 private:
  CaptureSource() = default;
  std::unique_ptr<device::CaptureDevice> device_;
  source::SourceInfo info_;
  std::vector<float> buf_;
};

}  // namespace huysync::sources
