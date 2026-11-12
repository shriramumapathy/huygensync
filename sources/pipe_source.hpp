// PipeSource: raw PCM from a pipe, a FIFO or standard input, in a declared format. Restores the
// `ffmpeg ... | huysyncd` workflow (finding 19: v12 parsed --source and stdin and never read them).
// The clock is declared too: a sender running in real time (ffmpeg -re) is live; one that writes as fast
// as the pipe accepts is pulled.
// Thread-safety: read() from the ingest thread; interrupt() from any thread.
#pragma once

#include <filesystem>
#include <memory>

#include "huysync/source/audio_source.hpp"

#include "posix/unique_fd.hpp"

namespace huysync::sources {

class PipeSource final : public source::AudioSource {
 public:
  // `path` "-" means standard input. Opens non-blocking; a FIFO with no writer yet is fine.
  static Result<std::unique_ptr<PipeSource>> open(const std::string& path,
                                                  const timeline::AudioFormat& format,
                                                  source::SourceClock clock);
  // Takes ownership of an already open descriptor (tests).
  static Result<std::unique_ptr<PipeSource>> adopt(int fd, const timeline::AudioFormat& format,
                                                   source::SourceClock clock, std::string name);
  ~PipeSource() override;
  [[nodiscard]] const source::SourceInfo& info() const noexcept override { return info_; }
  Result<source::SourceRead> read(std::span<std::byte> dst, Duration timeout) override;
  void interrupt() noexcept override;

 private:
  PipeSource() = default;
  backends::posix::UniqueFd fd_;
  backends::posix::UniqueFd wake_;
  source::SourceInfo info_;
};

}  // namespace huysync::sources
