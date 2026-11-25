#include "portal_logic.hpp"

namespace huysync::backends::portal {

std::string request_path(std::string_view unique_name, std::string_view token) {
  std::string sender(unique_name.substr(unique_name.starts_with(':') ? 1 : 0));
  for (char& c : sender) {
    if (c == '.') c = '_';
  }
  return "/org/freedesktop/portal/desktop/request/" + sender + "/" + std::string(token);
}

std::optional<std::string> path_from_uri(std::string_view uri) {
  constexpr std::string_view kScheme = "file://";
  if (!uri.starts_with(kScheme)) return std::nullopt;
  uri.remove_prefix(kScheme.size());
  if (uri.starts_with("localhost/")) uri.remove_prefix(9);
  if (!uri.starts_with('/')) return std::nullopt;  // a file on another host
  std::string out;
  out.reserve(uri.size());
  const auto hex = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (std::size_t i = 0; i < uri.size(); ++i) {
    if (uri[i] != '%') {
      out.push_back(uri[i]);
      continue;
    }
    if (i + 2 >= uri.size()) return std::nullopt;  // "%" needs two hex digits after it
    const int h = hex(uri[i + 1]);
    const int l = hex(uri[i + 2]);
    if (h < 0 || l < 0) return std::nullopt;
    const char decoded = static_cast<char>(h * 16 + l);
    if (decoded == '\0') return std::nullopt;  // no path holds a NUL
    out.push_back(decoded);
    i += 2;
  }
  return out;
}

}  // namespace huysync::backends::portal
