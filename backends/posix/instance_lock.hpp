// InstanceLock: at most one process works on a state directory at a time.
//
// Contract: acquire() takes an exclusive advisory lock on `<dir>/huysyncd.lock` without waiting and fails
// with kAlreadyExists when another holder exists. The lock goes when the object is destroyed or the process
// dies, however it dies; the file stays (deleting it would let two processes lock two different files).
// Thread-safety: none needed, one owner. Not real-time safe.
#pragma once

#include <filesystem>

#include "huysync/util/result.hpp"

#include "posix/unique_fd.hpp"

namespace huysync::backends::posix {

class InstanceLock {
 public:
  static Result<InstanceLock> acquire(const std::filesystem::path& dir);

 private:
  explicit InstanceLock(UniqueFd fd) noexcept : fd_(std::move(fd)) {}
  UniqueFd fd_;
};

}  // namespace huysync::backends::posix
