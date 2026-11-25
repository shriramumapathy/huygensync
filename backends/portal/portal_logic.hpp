// The parts of talking to the desktop portal that are not D-Bus calls: where a request's answer will
// appear, and a file URI turned back into a path. Pure functions; tested without a bus.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace huysync::backends::portal {

// The object path the portal answers a request on: its unique name without the colon, dots made
// underscores, then the token (xdg-desktop-portal's Request interface).
std::string request_path(std::string_view unique_name, std::string_view token);

// "file:///home/me/My%20Music/a.flac" -> "/home/me/My Music/a.flac"; nullopt for anything that is not a
// local file, or a malformed escape.
std::optional<std::string> path_from_uri(std::string_view uri);

}  // namespace huysync::backends::portal
