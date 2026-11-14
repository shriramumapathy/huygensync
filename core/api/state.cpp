#include "huysync/api/state.hpp"

namespace huysync::api {

Json state_diff(const Json& from, const Json& to) {
  if (!from.is_object() || !to.is_object()) return to;
  Json patch = Json::object();
  for (const auto& [key, value] : to.items()) {
    const auto old = from.find(key);
    if (old == from.end()) {
      patch[key] = value;
    } else if (*old != value) {
      patch[key] = state_diff(*old, value);
    }
  }
  for (const auto& [key, value] : from.items()) {
    if (!to.contains(key)) patch[key] = nullptr;
  }
  return patch;
}

void apply_state_patch(Json& state, const Json& patch) { state.merge_patch(patch); }

}  // namespace huysync::api
