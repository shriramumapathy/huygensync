#include "posix_filesystem.hpp"

#include <cerrno>
#include <cstring>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "unique_fd.hpp"

namespace huysync::backends::posix {
namespace {

Error errno_error(const std::string& what, const std::filesystem::path& p) {
  return Error{ErrorCode::kIo, what + " " + p.string() + ": " + std::strerror(errno)};
}

class PosixFileSystem final : public config::FileSystem {
 public:
  PosixFileSystem() : base_(config::make_std_filesystem()) {}

  Result<std::string> read(const std::filesystem::path& p) override { return base_->read(p); }

  Status write(const std::filesystem::path& p, std::string_view data) override {
    UniqueFd fd(::open(p.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, S_IRUSR | S_IWUSR));
    if (!fd.valid()) return errno_error("cannot create", p);
    std::size_t off = 0;
    while (off < data.size()) {
      const ssize_t n = ::write(fd.get(), data.data() + off, data.size() - off);
      if (n < 0) {
        if (errno == EINTR) continue;
        return errno_error("cannot write", p);
      }
      off += static_cast<std::size_t>(n);
    }
    if (::fsync(fd.get()) != 0) return errno_error("cannot sync", p);
    return ok_status();
  }

  Status rename(const std::filesystem::path& from, const std::filesystem::path& to) override {
    if (::rename(from.c_str(), to.c_str()) != 0) return errno_error("cannot rename to", to);
    UniqueFd dir(::open(to.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (dir.valid()) ::fsync(dir.get());  // best effort: the rename itself already happened
    return ok_status();
  }

  Status remove(const std::filesystem::path& p) override { return base_->remove(p); }
  Status create_directories(const std::filesystem::path& p) override {
    if (auto s = base_->create_directories(p); !s) return s;
    ::chmod(p.c_str(), S_IRWXU);  // state and config directories are private to the user
    return ok_status();
  }
  Result<std::vector<std::string>> list(const std::filesystem::path& dir) override {
    return base_->list(dir);
  }
  bool exists(const std::filesystem::path& p) override { return base_->exists(p); }

 private:
  std::unique_ptr<config::FileSystem> base_;
};

}  // namespace

std::unique_ptr<config::FileSystem> make_posix_filesystem() { return std::make_unique<PosixFileSystem>(); }

}  // namespace huysync::backends::posix
