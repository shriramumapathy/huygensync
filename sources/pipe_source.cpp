#include "pipe_source.hpp"

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

namespace huysync::sources {

Result<std::unique_ptr<PipeSource>> PipeSource::adopt(int fd, const timeline::AudioFormat& format,
                                                      source::SourceClock clock, std::string name) {
  backends::posix::UniqueFd owned(fd);
  if (auto v = timeline::validate(format); !v) return v.error();
  if (!owned.valid()) return Error{ErrorCode::kInvalidArgument, "invalid descriptor"};
  const int flags = ::fcntl(owned.get(), F_GETFL);
  if (flags < 0 || ::fcntl(owned.get(), F_SETFL, flags | O_NONBLOCK) < 0) {
    return Error{ErrorCode::kIo, std::string("fcntl: ") + std::strerror(errno)};
  }
  std::unique_ptr<PipeSource> s(new PipeSource());
  s->fd_ = std::move(owned);
  s->wake_.reset(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
  s->info_.name = std::move(name);
  s->info_.format = format;
  s->info_.clock = clock;
  return s;
}

Result<std::unique_ptr<PipeSource>> PipeSource::open(const std::string& path,
                                                     const timeline::AudioFormat& format,
                                                     source::SourceClock clock) {
  if (path == "-") return adopt(::dup(STDIN_FILENO), format, clock, "stdin");
  const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return Error{ErrorCode::kNotFound, "cannot open " + path + ": " + std::strerror(errno)};
  return adopt(fd, format, clock, std::filesystem::path(path).filename().string());
}

PipeSource::~PipeSource() = default;

void PipeSource::interrupt() noexcept {
  const std::uint64_t one = 1;
  [[maybe_unused]] const auto n = ::write(wake_.get(), &one, sizeof(one));
}

Result<source::SourceRead> PipeSource::read(std::span<std::byte> dst, Duration timeout) {
  source::SourceRead r;
  pollfd fds[2] = {{fd_.get(), POLLIN, 0}, {wake_.get(), POLLIN, 0}};
  const auto ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(timeout).count());
  const int pr = ::poll(fds, 2, ms);
  if (pr < 0 && errno != EINTR) return Error{ErrorCode::kIo, std::string("poll: ") + std::strerror(errno)};
  if ((fds[1].revents & POLLIN) != 0) {
    std::uint64_t v = 0;
    [[maybe_unused]] const auto n = ::read(wake_.get(), &v, sizeof(v));
  }
  if (pr <= 0 || (fds[0].revents & (POLLIN | POLLHUP)) == 0) return r;
  const ssize_t n = ::read(fd_.get(), dst.data(), dst.size());
  if (n > 0) {
    r.bytes = static_cast<std::size_t>(n);
  } else if (n == 0) {
    r.end_of_stream = true;  // the writer closed the pipe
  } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
    return Error{ErrorCode::kIo, std::string("read: ") + std::strerror(errno)};
  }
  return r;
}

}  // namespace huysync::sources
