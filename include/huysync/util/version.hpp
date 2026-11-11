// Library version.
// Contract: compile-time constants plus a runtime query that returns the same string.
// Thread-safety: immutable. Real-time safe.
#pragma once

#include <string_view>

namespace huysync::util {

inline constexpr int kVersionMajor = 0;
inline constexpr int kVersionMinor = 1;
inline constexpr int kVersionPatch = 0;

std::string_view version() noexcept;

}  // namespace huysync::util
