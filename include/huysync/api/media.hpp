// Media for Watch: what a video file holds, and its sound as a source that starts at a given time.
// Implemented with FFmpeg (sources/ffmpeg_source.cpp, a separate library) and by fakes in tests.
// Thread-safety: an implementation is called from one thread at a time (the device opener's).
// Not real-time safe: probing and opening read the file.
#pragma once

#include <memory>
#include <string>

#include "huysync/source/audio_source.hpp"
#include "huysync/util/result.hpp"

namespace huysync::api {

struct MediaInfo {
  std::string title;        // the file's own title, else its name without the extension
  std::string container;    // as FFmpeg names it: "matroska,webm", "mov,mp4,m4a,3gp,3g2,mj2", ...
  std::string video_codec;  // "h264", "hevc", "vp9", "av1", ...; empty: no picture
  std::string audio_codec;  // empty: no sound
  int width = 0;
  int height = 0;
  double duration_s = 0.0;  // 0: unknown (a stream)
  [[nodiscard]] bool has_video() const noexcept { return !video_codec.empty(); }
  [[nodiscard]] bool has_audio() const noexcept { return !audio_codec.empty(); }
};

class MediaReader {
 public:
  virtual ~MediaReader() = default;
  virtual Result<MediaInfo> probe(const std::string& path) = 0;
  // The file's first sound track from `start_s` seconds of media time (0 = its beginning), as a pulled
  // source at 48 kHz: frame k of the source is media time start_s + k / 48000.
  virtual Result<std::unique_ptr<source::AudioSource>> open_audio(const std::string& path,
                                                                  double start_s) = 0;
};

}  // namespace huysync::api
