// Group kind and sync level: how far apart the outputs of the group are, as one number to watch.
// Contract: `sync_level` is a pure function of the members' states, sync errors and latency sources.
// The skew is the daemon's own figure: the spread of the outputs' errors against the shared schedule. It
// says the outputs leave their devices together *if the latencies are right*; `basis` says what those
// latencies rest on, so a small skew over assumed latencies is not mistaken for sound that arrives together.
// Thread-safety: value types and pure functions. Not real-time safe (allocates).
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace huysync::api {

// What the group is made of. Earphones are worn: a microphone in the room cannot hear them, so they are
// never calibrated with test sweeps; their latencies come from what the earphones report.
enum class GroupKind : std::uint8_t { kSpeakers, kEarphones };
std::string_view to_string(GroupKind k) noexcept;
std::optional<GroupKind> group_kind_from_string(std::string_view s) noexcept;

// The owner's target: outputs of one group within 10 ms of each other, and within 5 ms to call it tight.
inline constexpr double kSkewTightMs = 5.0;
inline constexpr double kSkewTargetMs = 10.0;

enum class SyncVerdict : std::uint8_t {
  kIdle,        // nothing is playing
  kSettling,    // a member is still opening, priming or reconnecting
  kInSync,      // skew <= 5 ms
  kAcceptable,  // skew <= 10 ms
  kOutOfSync,   // skew > 10 ms
};
std::string_view to_string(SyncVerdict v) noexcept;

// What the members' latencies rest on; the group takes its weakest member's.
enum class SyncBasis : std::uint8_t {
  kAssumed,   // a default or a database guess
  kReported,  // the device's own delay report
  kMeasured,  // measured with the microphone, or entered by hand
};
std::string_view to_string(SyncBasis b) noexcept;
SyncBasis basis_from_latency_source(std::string_view source) noexcept;

struct MemberSync {
  bool playing = false;  // locked or degraded: audio is coming out
  double sync_error_ms = 0.0;
  SyncBasis basis = SyncBasis::kAssumed;
};

struct SyncLevel {
  SyncVerdict verdict = SyncVerdict::kIdle;
  double skew_ms = 0.0;  // largest minus smallest sync error among playing members
  std::size_t playing = 0;
  std::size_t members = 0;
  SyncBasis basis = SyncBasis::kAssumed;  // of the playing members
};

SyncLevel sync_level(const std::vector<MemberSync>& members) noexcept;

}  // namespace huysync::api
