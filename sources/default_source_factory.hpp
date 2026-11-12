// DefaultSourceFactory: every built-in source kind, created from validated API parameters.
//   tone      {frequency?, amplitude?}
//   silence   {}
//   file      {path}                       WAV built in; other formats through the injected decoder
//   pipe      {path?="-", rate, channels, format, clock="live"|"pulled"}
//   network   {token (64 hex), rate, channels, format, port?=0, bind?="127.0.0.1", allow_remote?=false}
//   capture   {}                           the injected capture factory (line-in)
//   loopback  {}                           the injected LoopbackProvider (system audio)
// A network source always needs a token (finding 2).
// Thread-safety: create() runs on the control thread.
#pragma once

#include <functional>

#include "huysync/api/services.hpp"
#include "huysync/source/loopback.hpp"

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

 private:
  Decoder decoder_;
  CaptureFactory capture_;
  source::LoopbackProvider* loopback_;
};

}  // namespace huysync::sources
