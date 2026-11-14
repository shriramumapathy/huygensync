// ParamReader: typed, range-checked access to a request's params (finding 5: rejected, not clamped).
// Usage: read every expected field, then call finish(), which also rejects unknown fields. The first
// problem found is kept and reported; later reads return empty optionals.
// Thread-safety: a local helper. Not real-time safe.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/api/protocol.hpp"
#include "huysync/util/types.hpp"

namespace huysync::api {

class ParamReader {
 public:
  explicit ParamReader(const Json& params);

  std::optional<std::string> string(std::string_view name, std::size_t max_len = 256, bool required = true);
  std::optional<double> number(std::string_view name, double min, double max, bool required = true);
  std::optional<std::int64_t> integer(std::string_view name, std::int64_t min, std::int64_t max,
                                      bool required = true);
  std::optional<bool> boolean(std::string_view name, bool required = true);
  // 1..128 printable ASCII characters.
  std::optional<DeviceId> device_id(std::string_view name = "id", bool required = true);
  // One of `choices`.
  std::optional<std::string> choice(std::string_view name, const std::vector<std::string_view>& choices,
                                    bool required = true);
  // A raw sub-object or array (validated by the caller).
  std::optional<Json> object(std::string_view name, bool required = true);
  std::optional<Json> array(std::string_view name, std::size_t max_items, bool required = true);

  // Records a validation failure found by the caller (keeps the first one).
  void reject(ErrorCode code, std::string message);

  // Error for the first problem, or for any field that was not read.
  Status finish();
  [[nodiscard]] bool ok() const noexcept { return !error_; }

 private:
  const Json* find(std::string_view name, bool required);
  void fail(std::string message);

  Json params_;  // a copy: a reader built from a temporary must not dangle
  std::vector<std::string> seen_;
  std::optional<Error> error_;
};

}  // namespace huysync::api
