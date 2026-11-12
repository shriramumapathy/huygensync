#include "huysync/config/filesystem.hpp"

#include <fstream>
#include <iterator>
#include <system_error>

namespace huysync::config {
namespace {

Error io_error(const std::string& what, const std::filesystem::path& p, const std::error_code& ec = {}) {
  std::string msg = what + " " + p.string();
  if (ec) msg += ": " + ec.message();
  return Error{ErrorCode::kIo, msg};
}

class StdFileSystem final : public FileSystem {
 public:
  Result<std::string> read(const std::filesystem::path& p) override {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(p, ec)) return Error{ErrorCode::kNotFound, "no file " + p.string()};
    std::ifstream in(p, std::ios::binary);
    if (!in) return io_error("cannot open", p);
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) return io_error("cannot read", p);
    return data;
  }
  Status write(const std::filesystem::path& p, std::string_view data) override {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) return io_error("cannot create", p);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.flush();
    if (!out) return io_error("cannot write", p);
    return ok_status();
  }
  Status rename(const std::filesystem::path& from, const std::filesystem::path& to) override {
    std::error_code ec;
    std::filesystem::rename(from, to, ec);
    if (ec) return io_error("cannot rename to", to, ec);
    return ok_status();
  }
  Status remove(const std::filesystem::path& p) override {
    std::error_code ec;
    std::filesystem::remove(p, ec);
    if (ec) return io_error("cannot remove", p, ec);
    return ok_status();
  }
  Status create_directories(const std::filesystem::path& p) override {
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
    if (ec) return io_error("cannot create directory", p, ec);
    return ok_status();
  }
  Result<std::vector<std::string>> list(const std::filesystem::path& dir) override {
    std::vector<std::string> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return out;
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
      if (e.is_regular_file(ec)) out.push_back(e.path().filename().string());
    }
    if (ec) return io_error("cannot list", dir, ec);
    return out;
  }
  bool exists(const std::filesystem::path& p) override {
    std::error_code ec;
    return std::filesystem::exists(p, ec);
  }
};

}  // namespace

std::unique_ptr<FileSystem> make_std_filesystem() { return std::make_unique<StdFileSystem>(); }

}  // namespace huysync::config
