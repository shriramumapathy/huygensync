// SHA-256 (FIPS 180-4), for storing secrets as digests (the phone remote's device tokens). Not used where
// speed matters. Thread-safety: a pure function. Not real-time safe (it is not meant for audio threads).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace huysync::util {

std::array<std::uint8_t, 32> sha256(std::string_view data);
// The digest as 64 lower-case hex digits.
std::string sha256_hex(std::string_view data);

}  // namespace huysync::util
