#include "huysync/api/source_words.hpp"

#include <array>

namespace huysync::api {

namespace {
bool starts(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }
bool ends(std::string_view s, std::string_view p) {
  return s.size() >= p.size() && s.substr(s.size() - p.size()) == p;
}
}  // namespace

std::string source_words(std::string_view name) {
  if (name.empty()) return "Nothing playing";
  if (starts(name, "loopback:")) return "This computer's sound";
  if (starts(name, "capture:")) return "Line-in";
  if (starts(name, "network:")) return "Another computer";
  if (starts(name, "mix of")) return "Several at once";
  if (name == "tone") return "Test tone";
  if (name == "click") return "Clicks";
  if (name == "silence") return "Silence";
  // A file plays under its own name; anything else came down a pipe from another program.
  // A video watched (Watch) is named the same way.
  constexpr std::array kAudio{".wav", ".flac", ".mp3",  ".ogg", ".opus", ".m4a", ".aac", ".aiff", ".wv",
                              ".mkv", ".mp4",  ".webm", ".mov", ".avi",  ".m4v", ".ts",  ".mpg"};
  for (const char* ext : kAudio) {
    if (ends(name, ext)) return std::string(name.substr(name.find_last_of('/') + 1));
  }
  return "Another program";
}

}  // namespace huysync::api
