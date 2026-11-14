// Entitlements: the one place where the product could decide that a feature is not included.
// Contract: allows() is asked with a method's area ("output", "calibration", "group", ...) before each
// request runs; a refusal is answered with kPermission and the handler is not called. Nothing is built
// behind this yet: no accounts, keys or network. A daemon without an Entitlements allows everything.
// Thread-safety: allows() is called on the control thread only. Not real-time safe.
#pragma once

#include <string_view>

namespace huysync::api {

class Entitlements {
 public:
  virtual ~Entitlements() = default;
  [[nodiscard]] virtual bool allows(std::string_view feature) const = 0;
};

}  // namespace huysync::api
