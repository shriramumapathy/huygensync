// FfmpegSource: any file FFmpeg can decode, as a pulled source of float at 48 kHz (mono or stereo).
// Built only when the FFmpeg development libraries are present (HUYSYNC_WITH_FFMPEG). FFmpeg is LGPL: this
// is a separate library linked dynamically by the daemon, never compiled into libhuysync.
// Thread-safety: read() from the ingest thread only.
#pragma once

#include <memory>
#include <string>

#include "huysync/source/audio_source.hpp"

namespace huysync::sources {

Result<std::unique_ptr<source::AudioSource>> open_ffmpeg_source(const std::string& path);

}  // namespace huysync::sources
