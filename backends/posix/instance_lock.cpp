#include "posix/instance_lock.hpp"

#include <cerrno>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>

namespace huysync::backends::posix {

Result<InstanceLock> InstanceLock::acquire(const std::filesystem::path& dir) {
  const auto path = dir / "huysyncd.lock";
  UniqueFd fd(::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, S_IRUSR | S_IWUSR));
  if (!fd.valid()) {
    return Error{ErrorCode::kIo, "cannot open " + path.string() + ": " + std::strerror(errno)};
  }
  if (::flock(fd.get(), LOCK_EX | LOCK_NB) != 0) {
    if (errno == EWOULDBLOCK) {
      return Error{ErrorCode::kAlreadyExists,
                   "another huysyncd is running on this state directory, or is still shutting down"};
    }
    return Error{ErrorCode::kIo, "cannot lock " + path.string() + ": " + std::strerror(errno)};
  }
  return InstanceLock(std::move(fd));
}

}  // namespace huysync::backends::posix
