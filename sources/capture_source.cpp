#include "capture_source.hpp"

#include <cstring>

namespace huysync::sources {

Result<std::unique_ptr<CaptureSource>> CaptureSource::open(std::unique_ptr<device::CaptureDevice> device,
                                                           std::string_view kind) {
  if (!device) return Error{ErrorCode::kInvalidArgument, "no capture device"};
  device::StreamRequest req;
  auto fmt = device->open(req);
  if (!fmt) return fmt.error();
  std::unique_ptr<CaptureSource> s(new CaptureSource());
  s->info_.name = std::string(kind) + ":" + device->info().name;
  s->info_.format = timeline::AudioFormat{fmt->rate, fmt->channels, timeline::SampleFormat::kF32};
  s->info_.clock = source::SourceClock::kLive;
  if (auto v = timeline::validate(s->info_.format); !v) {
    device->close();
    return v.error();
  }
  s->device_ = std::move(device);
  return s;
}

CaptureSource::~CaptureSource() {
  if (device_) device_->close();
}

Result<source::SourceRead> CaptureSource::read(std::span<std::byte> dst, Duration timeout) {
  const std::size_t ch = info_.format.channels;
  const std::size_t frames = dst.size() / (4 * ch);
  buf_.resize(frames * ch);
  auto c = device_->read(buf_, timeout);
  if (!c) return c.error();
  if (c->frames > 0) std::memcpy(dst.data(), buf_.data(), c->frames * ch * 4);
  return source::SourceRead{c->frames * ch * 4, false};
}

}  // namespace huysync::sources
