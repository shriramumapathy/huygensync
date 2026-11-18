// DefaultSourceFactory: every built-in source kind, created from validated API parameters.
//   tone      {frequency?, amplitude?}
//   silence   {}
//   file      {path, loop?=false}          WAV built in; other formats through the injected decoder
//   pipe      {path?="-", rate, channels, format, clock="live"|"pulled"}
//   network   {token (64 hex), rate, channels, format, port?=0, bind?="127.0.0.1", allow_remote?=false}
//   capture   {}                           the injected capture factory (line-in)
//   loopback  {}                           the injected LoopbackProvider (system audio)
//   mix       {sources: [{kind, params?, gain?=1}] (1..8, no mix inside a mix),
//              duck?: {voice, threshold_db?=-40, depth_db?=-12, attack_ms?=20, release_ms?=500}}
// A network source always needs a token (finding 2).
// Thread-safety: create() runs on the control thread.
#pragma once

#include <functional>

#include "huysync/api/services.hpp"
#include "huysync/source/loopback.hpp"

#include "mix_source.hpp"

namespace huysync::sources {

using Decoder = std::function<Result<std::unique_ptr<source::AudioSource>>(const std::string& path)>;
using CaptureFactory = std::function<Result<std::unique_ptr<device::CaptureDevice>>()>;

class DefaultSourceFactory final : public api::SourceFactory {
 public:
  DefaultSourceFactory(Decoder decoder = {}, CaptureFactory capture = {},
                       source::LoopbackProvider* loopback = nullptr);
  [[nodiscard]] std::vector<api::SourceKind> kinds() const override;
  Result<std::unique_ptr<source::AudioSource>> create(std::string_view kind,
                                                      const api::Json& params) override;
  Status set_mix_gain(std::size_t index, float gain) override;
  [[nodiscard]] api::Json mix_state() const override;

 private:
  Decoder decoder_;
  CaptureFactory capture_;
  source::LoopbackProvider* loopback_;
  Result<std::unique_ptr<source::AudioSource>> create_mix(const api::Json& params);
  // The latest mix's gains (shared with it) and kinds.
  std::shared_ptr<MixControl> mix_;
  std::vector<std::string> mix_kinds_;
};

}  // namespace huysync::sources
