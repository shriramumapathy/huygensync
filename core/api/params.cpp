#include "huysync/api/params.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace huysync::api {

ParamReader::ParamReader(const Json& params) : params_(params) {
  if (!params_.is_object()) error_ = Error{ErrorCode::kInvalidArgument, "params must be an object"};
}

void ParamReader::fail(std::string message) {
  if (!error_) error_ = Error{ErrorCode::kInvalidArgument, std::move(message)};
}

const Json* ParamReader::find(std::string_view name, bool required) {
  if (error_) return nullptr;
  seen_.emplace_back(name);
  const auto it = params_.find(name);
  if (it == params_.end() || it->is_null()) {
    if (required) fail("missing parameter '" + std::string(name) + "'");
    return nullptr;
  }
  return &*it;
}

std::optional<std::string> ParamReader::string(std::string_view name, std::size_t max_len, bool required) {
  const Json* v = find(name, required);
  if (v == nullptr) return std::nullopt;
  if (!v->is_string()) {
    fail("'" + std::string(name) + "' must be a string");
    return std::nullopt;
  }
  const auto& s = v->get_ref<const std::string&>();
  if (s.size() > max_len) {
    error_ = Error{ErrorCode::kOutOfRange, "'" + std::string(name) + "' is too long"};
    return std::nullopt;
  }
  return s;
}

std::optional<double> ParamReader::number(std::string_view name, double min, double max, bool required) {
  const Json* v = find(name, required);
  if (v == nullptr) return std::nullopt;
  if (!v->is_number()) {
    fail("'" + std::string(name) + "' must be a number");
    return std::nullopt;
  }
  const double d = v->get<double>();
  if (!std::isfinite(d) || d < min || d > max) {
    error_ = Error{ErrorCode::kOutOfRange, "'" + std::string(name) + "' must be within " +
                                               std::to_string(min) + ".." + std::to_string(max)};
    return std::nullopt;
  }
  return d;
}

std::optional<std::int64_t> ParamReader::integer(std::string_view name, std::int64_t min, std::int64_t max,
                                                 bool required) {
  const Json* v = find(name, required);
  if (v == nullptr) return std::nullopt;
  if (!v->is_number_integer()) {
    fail("'" + std::string(name) + "' must be an integer");
    return std::nullopt;
  }
  // Values beyond int64 arrive as unsigned; anything above max is rejected either way.
  if (v->is_number_unsigned() &&
      v->get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
    error_ = Error{ErrorCode::kOutOfRange, "'" + std::string(name) + "' is out of range"};
    return std::nullopt;
  }
  const auto i = v->get<std::int64_t>();
  if (i < min || i > max) {
    error_ = Error{ErrorCode::kOutOfRange, "'" + std::string(name) + "' must be within " +
                                               std::to_string(min) + ".." + std::to_string(max)};
    return std::nullopt;
  }
  return i;
}

std::optional<bool> ParamReader::boolean(std::string_view name, bool required) {
  const Json* v = find(name, required);
  if (v == nullptr) return std::nullopt;
  if (!v->is_boolean()) {
    fail("'" + std::string(name) + "' must be true or false");
    return std::nullopt;
  }
  return v->get<bool>();
}

std::optional<DeviceId> ParamReader::device_id(std::string_view name, bool required) {
  auto s = string(name, 128, required);
  if (!s) return std::nullopt;
  const bool printable = std::all_of(s->begin(), s->end(), [](char c) { return c >= 0x20 && c <= 0x7E; });
  if (s->empty() || !printable) {
    reject(ErrorCode::kInvalidArgument, "'" + std::string(name) + "' must be 1..128 printable characters");
    return std::nullopt;
  }
  return DeviceId{*s};
}

std::optional<std::string> ParamReader::choice(std::string_view name,
                                               const std::vector<std::string_view>& choices, bool required) {
  auto s = string(name, 64, required);
  if (!s) return std::nullopt;
  if (std::find(choices.begin(), choices.end(), *s) == choices.end()) {
    std::string list;
    for (auto c : choices) list += (list.empty() ? "" : ", ") + std::string(c);
    error_ = Error{ErrorCode::kOutOfRange, "'" + std::string(name) + "' must be one of: " + list};
    return std::nullopt;
  }
  return s;
}

std::optional<Json> ParamReader::object(std::string_view name, bool required) {
  const Json* v = find(name, required);
  if (v == nullptr) return std::nullopt;
  if (!v->is_object()) {
    fail("'" + std::string(name) + "' must be an object");
    return std::nullopt;
  }
  return *v;
}

std::optional<Json> ParamReader::array(std::string_view name, std::size_t max_items, bool required) {
  const Json* v = find(name, required);
  if (v == nullptr) return std::nullopt;
  if (!v->is_array()) {
    fail("'" + std::string(name) + "' must be an array");
    return std::nullopt;
  }
  if (v->size() > max_items) {
    error_ = Error{ErrorCode::kOutOfRange, "'" + std::string(name) + "' has too many items"};
    return std::nullopt;
  }
  return *v;
}

void ParamReader::reject(ErrorCode code, std::string message) {
  if (!error_) error_ = Error{code, std::move(message)};
}

Status ParamReader::finish() {
  if (error_) return *error_;
  for (const auto& [key, value] : params_.items()) {
    if (std::find(seen_.begin(), seen_.end(), key) == seen_.end()) {
      return Error{ErrorCode::kInvalidArgument, "unknown parameter '" + key + "'"};
    }
  }
  return ok_status();
}

}  // namespace huysync::api
