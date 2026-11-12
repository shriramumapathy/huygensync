#include "huysync/config/store.hpp"

#include <algorithm>

namespace huysync::config {
namespace {

bool valid_component(std::string_view c) noexcept {
  if (c.empty() || c.size() > 96 || c.front() == '.') return false;
  return std::all_of(c.begin(), c.end(), [](char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' ||
           ch == '_' || ch == '-';
  });
}

constexpr std::string_view kTempMarker = ".tmp-";

}  // namespace

bool is_valid_key(std::string_view key) noexcept {
  const auto slash = key.find('/');
  if (slash == std::string_view::npos)
    return valid_component(key) && key.find(kTempMarker) == std::string_view::npos;
  const auto dir = key.substr(0, slash);
  const auto name = key.substr(slash + 1);
  return valid_component(dir) && valid_component(name) && name.find('/') == std::string_view::npos &&
         name.find(kTempMarker) == std::string_view::npos;
}

FileStore::FileStore(FileSystem& fs, std::filesystem::path root) : fs_(fs), root_(std::move(root)) {
  // Subdirectories (profiles/) are swept the first time they are written to.
  sweep_temporaries(root_);
}

void FileStore::sweep_temporaries(const std::filesystem::path& dir) {
  auto names = fs_.list(dir);
  if (!names) return;
  for (const auto& n : *names) {
    if (n.find(kTempMarker) != std::string::npos) (void)fs_.remove(dir / n);
  }
}

Result<std::string> FileStore::read(const std::string& key) {
  if (!is_valid_key(key)) return Error{ErrorCode::kInvalidArgument, "invalid key"};
  const std::lock_guard lock(mutex_);
  return fs_.read(root_ / key);
}

Status FileStore::write(const std::string& key, std::string_view contents) {
  if (!is_valid_key(key)) return Error{ErrorCode::kInvalidArgument, "invalid key"};
  const std::lock_guard lock(mutex_);
  const std::filesystem::path target = root_ / key;
  if (auto s = fs_.create_directories(target.parent_path()); !s) return s;
  if (key.find('/') != std::string::npos && counter_ == 0) sweep_temporaries(target.parent_path());
  const std::filesystem::path tmp =
      target.parent_path() /
      (target.filename().string() + std::string(kTempMarker) + std::to_string(++counter_));
  if (auto s = fs_.write(tmp, contents); !s) {
    (void)fs_.remove(tmp);
    return s;
  }
  if (auto s = fs_.rename(tmp, target); !s) {
    (void)fs_.remove(tmp);
    return s;
  }
  return ok_status();
}

Status FileStore::remove(const std::string& key) {
  if (!is_valid_key(key)) return Error{ErrorCode::kInvalidArgument, "invalid key"};
  const std::lock_guard lock(mutex_);
  if (!fs_.exists(root_ / key)) return Error{ErrorCode::kNotFound, "no such document"};
  return fs_.remove(root_ / key);
}

Result<std::vector<std::string>> FileStore::list(const std::string& dir) {
  if (!dir.empty() && (!is_valid_key(dir) || dir.find('/') != std::string::npos)) {
    return Error{ErrorCode::kInvalidArgument, "invalid directory"};
  }
  const std::lock_guard lock(mutex_);
  auto names = fs_.list(dir.empty() ? root_ : root_ / dir);
  if (!names) return names.error();
  std::vector<std::string> keys;
  for (const auto& n : *names) {
    if (n.find(kTempMarker) != std::string::npos || n.ends_with(".corrupt")) continue;
    keys.push_back(dir.empty() ? n : dir + "/" + n);
  }
  std::sort(keys.begin(), keys.end());
  return keys;
}

Status FileStore::quarantine(const std::string& key) {
  if (!is_valid_key(key)) return Error{ErrorCode::kInvalidArgument, "invalid key"};
  const std::lock_guard lock(mutex_);
  return fs_.rename(root_ / key, root_ / (key + ".corrupt"));
}

}  // namespace huysync::config
