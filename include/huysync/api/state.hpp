// State: how the daemon tells every frontend what changed.
// Contract: `state.get` returns the whole controllable state with a revision. Each later change arrives as
// a "state" event {"revision": N, "patch": P}, where P is a JSON merge patch (RFC 7386) from revision N-1
// to N. A client keeps the snapshot, ignores events whose revision is not above its own, and applies the
// rest in order with apply_state_patch(); what it then holds equals a fresh `state.get`. The state never
// contains null (in a merge patch null means "remove"), and arrays are replaced whole.
// Thread-safety: pure functions. Not real-time safe.
#pragma once

#include "huysync/api/protocol.hpp"

namespace huysync::api {

// The merge patch that turns `from` into `to`. An empty object means "no difference" when both are objects.
[[nodiscard]] Json state_diff(const Json& from, const Json& to);
// Applies a patch made by state_diff().
void apply_state_patch(Json& state, const Json& patch);

}  // namespace huysync::api
