// FfmpegSource: any file FFmpeg can decode, as a pulled source of float at 48 kHz (mono or stereo).
// Built only when the FFmpeg development libraries are present (HUYSYNC_WITH_FFMPEG). FFmpeg is LGPL: this
// is a separate library linked dynamically by the daemon, never compiled into libhuysync.
// Thread-safety: read() from the ingest thread only.
#pragma once

#include <memory>
#include <string>

#include "huysync/api/media.hpp"
#include "huysync/source/audio_source.hpp"

namespace huysync::sources {

// `start_s`: media seconds to start from (Watch's seek); 0 plays the file from its beginning.
Result<std::unique_ptr<source::AudioSource>> open_ffmpeg_source(const std::string& path,
                                                                double start_s = 0.0);

// What a file holds: Watch's look before it plays.
Result<api::MediaInfo> probe_media(const std::string& path);

// Both of the above behind the core interface the Watch session uses.
std::unique_ptr<api::MediaReader> make_media_reader();

}  // namespace huysync::sources
