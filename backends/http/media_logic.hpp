// Pure pieces of the media server (media_server.cpp): the byte range a client asks for, a file's type by
// its extension, and the response head (with the headers DLNA TVs look for). Testable without sockets.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace huysync::webui {

struct ByteRange {
  std::uint64_t first = 0;
  std::uint64_t last = 0;  // inclusive
  [[nodiscard]] std::uint64_t length() const noexcept { return last - first + 1; }
};

// "bytes=a-b", "bytes=a-" or "bytes=-n" against a file of `size` bytes. nullopt: the whole file (no
// header, or a form this server does not do, such as several ranges); an empty range (start past the end)
// is reported by `unsatisfiable`.
std::optional<ByteRange> parse_range(std::string_view header, std::uint64_t size, bool& unsatisfiable);

// "video/mp4", "video/x-matroska", ... by extension; "application/octet-stream" when unknown.
std::string media_type(std::string_view path);

// The head of a 200 or 206 response (Connection: close; no body).
std::string media_head(int status, std::string_view type, std::uint64_t size,
                       const std::optional<ByteRange>& r);

}  // namespace huysync::webui
