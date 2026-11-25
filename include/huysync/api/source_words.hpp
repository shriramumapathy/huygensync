// What a source is called where people see it (the tray, the terminal interface): the daemon names a
// source for logs and the API ("loopback:Main zone", "network:7481", a file's name); people read what it
// is ("This computer's sound"). Mirrors apps/webui/src/ui/sources.ts.
// Thread-safety: pure function. Not real-time safe (allocates).
#pragma once

#include <string>
#include <string_view>

namespace huysync::api {

// `name` as SourceInfo::name has it (engine.status "source"); empty: nothing is playing.
[[nodiscard]] std::string source_words(std::string_view name);

}  // namespace huysync::api
