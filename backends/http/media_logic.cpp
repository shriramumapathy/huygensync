#include "media_logic.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace huysync::webui {

namespace {
std::optional<std::uint64_t> number(std::string_view s) {
  if (s.empty() || s.size() > 19) return std::nullopt;
  std::uint64_t v = 0;
  const auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
  if (ec != std::errc{} || p != s.data() + s.size()) return std::nullopt;
  return v;
}
}  // namespace

std::optional<ByteRange> parse_range(std::string_view h, std::uint64_t size, bool& unsatisfiable) {
  unsatisfiable = false;
  constexpr std::string_view kUnit = "bytes=";
  if (!h.starts_with(kUnit) || size == 0) return std::nullopt;
  h.remove_prefix(kUnit.size());
  if (h.find(',') != std::string_view::npos) return std::nullopt;  // several ranges: send it all
  const auto dash = h.find('-');
  if (dash == std::string_view::npos) return std::nullopt;
  const auto a = h.substr(0, dash);
  const auto b = h.substr(dash + 1);
  if (a.empty()) {  // the last n bytes
    const auto n = number(b);
    if (!n || *n == 0) return std::nullopt;
    return ByteRange{size - std::min(*n, size), size - 1};
  }
  const auto first = number(a);
  if (!first) return std::nullopt;
  if (*first >= size) {
    unsatisfiable = true;
    return std::nullopt;
  }
  std::uint64_t last = size - 1;
  if (!b.empty()) {
    const auto l = number(b);
    if (!l || *l < *first) return std::nullopt;
    last = std::min(*l, size - 1);
  }
  return ByteRange{*first, last};
}

std::string media_type(std::string_view path) {
  const auto dot = path.rfind('.');
  if (dot == std::string_view::npos) return "application/octet-stream";
  std::string ext(path.substr(dot + 1));
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (ext == "mp4" || ext == "m4v") return "video/mp4";
  if (ext == "mkv") return "video/x-matroska";
  if (ext == "webm") return "video/webm";
  if (ext == "mov") return "video/quicktime";
  if (ext == "avi") return "video/x-msvideo";
  if (ext == "ts" || ext == "m2ts" || ext == "mts") return "video/mp2t";
  if (ext == "mpg" || ext == "mpeg") return "video/mpeg";
  if (ext == "wmv") return "video/x-ms-wmv";
  if (ext == "ogv") return "video/ogg";
  if (ext == "3gp") return "video/3gpp";
  if (ext == "flv") return "video/x-flv";
  return "application/octet-stream";
}

std::string media_head(int status, std::string_view type, std::uint64_t size,
                       const std::optional<ByteRange>& r) {
  std::string h = status == 206 ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n";
  h += "Content-Type: ";
  h += type;
  h += "\r\nAccept-Ranges: bytes\r\nContent-Length: ";
  h += std::to_string(r ? r->length() : size);
  h += "\r\n";
  if (r) {
    h += "Content-Range: bytes " + std::to_string(r->first) + "-" + std::to_string(r->last) + "/" +
         std::to_string(size) + "\r\n";
  }
  // DLNA TVs play a stream only when it says it can be streamed and seeked by byte.
  h += "transferMode.dlna.org: Streaming\r\n";
  h += "contentFeatures.dlna.org: "
       "DLNA.ORG_OP=01;DLNA.ORG_CI=0;DLNA.ORG_FLAGS=01700000000000000000000000000000\r\n";
  h += "Cache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nConnection: close\r\n\r\n";
  return h;
}

}  // namespace huysync::webui
