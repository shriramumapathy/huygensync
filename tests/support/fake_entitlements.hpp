// FakeEntitlements: allows everything except the areas a test denies.
#pragma once

#include <set>
#include <string>

#include "huysync/api/entitlements.hpp"

namespace huysync::test {

class FakeEntitlements final : public api::Entitlements {
 public:
  [[nodiscard]] bool allows(std::string_view feature) const override {
    ++asked;
    return !denied.contains(std::string(feature));
  }
  std::set<std::string> denied;
  mutable int asked = 0;
};

}  // namespace huysync::test
