// Internal: RAII handle and the shared open/negotiate code for ALSA playback and capture.
#pragma once

#include <memory>
#include <string>

#include <alsa/asoundlib.h>

#include "huysync/device/output_device.hpp"

namespace huysync::backends::alsa::detail {

struct PcmCloser {
  void operator()(snd_pcm_t* p) const noexcept { snd_pcm_close(p); }
};
using PcmPtr = std::unique_ptr<snd_pcm_t, PcmCloser>;

snd_pcm_format_t to_alsa(timeline::SampleFormat f) noexcept;

Result<PcmPtr> open_pcm(const std::string& name, const std::string& config, snd_pcm_stream_t stream);

struct Negotiated {
  device::StreamFormat format;
  std::int64_t target = 0;  // frames the engine intends to keep queued
};
// Negotiates hw and sw parameters and reads back what the device actually accepted (finding 18).
Result<Negotiated> negotiate(snd_pcm_t* pcm, const device::StreamRequest& req, bool playback);

}  // namespace huysync::backends::alsa::detail
