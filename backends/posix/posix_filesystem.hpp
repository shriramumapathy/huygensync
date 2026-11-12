// PosixFileSystem: FileSystem with durability. write() fsyncs the file; rename() fsyncs the directory, so
// after a power cut the store holds either the old or the new document. Files are created 0600.
#pragma once

#include <memory>

#include "huysync/config/filesystem.hpp"

namespace huysync::backends::posix {

std::unique_ptr<config::FileSystem> make_posix_filesystem();

}  // namespace huysync::backends::posix
