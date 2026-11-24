// Doctor: what is wrong, in words a person can act on. A pure function from what the daemon knows (the
// ownership status, the group, the outputs, the services it has) to findings, each with a stable code a
// test or a frontend can rely on, a title and what to do.
// Thread-safety: pure functions. Not real-time safe (allocates).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/api/receivers.hpp"

namespace huysync::api {

enum class Severity : std::uint8_t { kError, kWarning, kInfo };
std::string_view to_string(Severity s) noexcept;

struct Finding {
  std::string code;  // e.g. "output.lost", "ownership.card_busy"
  Severity severity = Severity::kWarning;
  std::string title;
  std::string fix;
};

struct DoctorOutput {
  std::string id;
  std::string name;
  std::string state;           // engine::to_string(OutputState)
  std::string health;          // good | fair | poor
  std::string latency_source;  // the estimator's source, "default" when none
  bool muted = false;
};

struct DoctorFacts {
  bool ownership_available = false;  // the daemon takes outputs from the desktop
  bool owned = false;
  std::vector<std::string> ownership_problems;
  std::vector<std::string> headphones_need_setup;  // card indices whose jack could be an output of its own
  bool bluetooth = true;                           // a Bluetooth manager is there
  bool microphone = true;                          // a calibration service is there
  std::string group_kind = "speakers";
  bool auto_calibrate = true;
  std::vector<DoctorOutput> outputs;
  std::vector<std::string> waiting;  // known outputs not here
  std::string source;                // empty: none selected
  bool source_active = false;
  std::string sync_verdict = "idle";
  double skew_ms = 0.0;
  double volume = 1.0;
  std::vector<ReceiverState> receivers;  // P25; empty when nothing can tell
};

std::vector<Finding> diagnose(const DoctorFacts& facts);
// The kind of one ownership problem, from the words the ownership coordinator uses.
std::string ownership_problem_code(std::string_view problem);

}  // namespace huysync::api
