// Result<T>: a value or a typed error, for recoverable failures.
// Contract: accessing value() on an error (or error() on a value) is a programmer error and terminates
// through an assertion-style check. Thread-safety: a value type. Real-time safe when the Error carries no
// message (Error{code}), because an empty std::string does not allocate.
#pragma once

#include <cstdlib>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>

namespace huysync {

enum class ErrorCode {
  kInvalidArgument,
  kOutOfRange,
  kNotFound,
  kAlreadyExists,
  kTimeout,
  kDisconnected,
  kIo,
  kParse,
  kUnsupported,
  kBusy,
  kOverrun,
  kUnderrun,
  kPermission,
  kCancelled,
  kCorrupt,
  kUnavailable,
  kInternal,
};

std::string_view to_string(ErrorCode code) noexcept;

struct Error {
  ErrorCode code = ErrorCode::kInternal;
  std::string message;

  Error() = default;
  explicit Error(ErrorCode c) noexcept : code(c) {}
  Error(ErrorCode c, std::string msg) : code(c), message(std::move(msg)) {}
  // "<code>: <message>" for logs and API replies.
  [[nodiscard]] std::string describe() const;
};

namespace detail {
[[noreturn]] inline void bad_result_access() noexcept { std::abort(); }
}  // namespace detail

template <typename T>
class [[nodiscard]] Result {
  static_assert(!std::is_same_v<std::remove_cvref_t<T>, Error>, "Result<Error> is not meaningful");

 public:
  Result(T value) : v_(std::in_place_index<0>, std::move(value)) {}      // NOLINT: implicit by design
  Result(Error error) : v_(std::in_place_index<1>, std::move(error)) {}  // NOLINT: implicit by design

  [[nodiscard]] bool ok() const noexcept { return v_.index() == 0; }
  explicit operator bool() const noexcept { return ok(); }

  T& value() & {
    if (!ok()) detail::bad_result_access();
    return std::get<0>(v_);
  }
  const T& value() const& {
    if (!ok()) detail::bad_result_access();
    return std::get<0>(v_);
  }
  T&& value() && {
    if (!ok()) detail::bad_result_access();
    return std::get<0>(std::move(v_));
  }
  const Error& error() const& {
    if (ok()) detail::bad_result_access();
    return std::get<1>(v_);
  }
  T value_or(T fallback) const& { return ok() ? std::get<0>(v_) : std::move(fallback); }
  T* operator->() { return &value(); }
  const T* operator->() const { return &value(); }
  T& operator*() & { return value(); }
  const T& operator*() const& { return value(); }

 private:
  std::variant<T, Error> v_;
};

template <>
class [[nodiscard]] Result<void> {
 public:
  Result() = default;
  Result(Error error) : error_(std::move(error)), ok_(false) {}  // NOLINT: implicit by design
  [[nodiscard]] bool ok() const noexcept { return ok_; }
  explicit operator bool() const noexcept { return ok_; }
  const Error& error() const& {
    if (ok_) detail::bad_result_access();
    return error_;
  }

 private:
  Error error_;
  bool ok_ = true;
};

using Status = Result<void>;

inline Status ok_status() { return {}; }

}  // namespace huysync
