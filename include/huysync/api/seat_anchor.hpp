// anchor_seat: makes a measurement from the phone's microphone (P22) absolute.
// Every speaker's arrival in one recording carries the same unknown delay: the phone's input latency and
// its clock-sync error. Their differences are exact; the common part is not. It is taken from an output
// whose latency is already known (a computer-microphone measurement, or the device's own delay report):
// that output's measurement is set to its known figure and every other one moves with it. With none, the
// group's average latency is kept as it was, so lip-sync keeps its previous figure ("anchored": false).
// Thread-safety: a pure function.
#pragma once

#include <functional>
#include <optional>

#include "huysync/api/protocol.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

// How much an output's current latency figure is trusted, or nothing when it is only a guess.
using KnownLatency = std::function<std::optional<double>(const DeviceId& id)>;

// Takes a calibration report (AcousticCalibrator::to_json) and returns it with measured_ms and error_ms
// shifted, plus "anchored" (bool), "anchor" (the device id, when anchored) and "shift_ms".
Json anchor_seat(Json report, const KnownLatency& known);

}  // namespace huysync::api
