// RAII for the sd-bus handles this backend uses.
#pragma once

#include <memory>
#include <string>

#include <systemd/sd-bus.h>

namespace huysync::backends::linux_ownership {

struct BusClose {
  void operator()(sd_bus* b) const noexcept { sd_bus_flush_close_unref(b); }
};
struct SlotUnref {
  void operator()(sd_bus_slot* s) const noexcept { sd_bus_slot_unref(s); }
};
struct MessageUnref {
  void operator()(sd_bus_message* m) const noexcept { sd_bus_message_unref(m); }
};
using BusPtr = std::unique_ptr<sd_bus, BusClose>;
using SlotPtr = std::unique_ptr<sd_bus_slot, SlotUnref>;
using MessagePtr = std::unique_ptr<sd_bus_message, MessageUnref>;

// An sd_bus_error that frees itself.
class BusError {
 public:
  BusError() = default;
  ~BusError() { sd_bus_error_free(&e_); }
  BusError(const BusError&) = delete;
  BusError& operator=(const BusError&) = delete;
  sd_bus_error* get() noexcept { return &e_; }
  [[nodiscard]] std::string name() const { return e_.name != nullptr ? e_.name : ""; }
  [[nodiscard]] std::string message() const { return e_.message != nullptr ? e_.message : ""; }

 private:
  sd_bus_error e_{};
};

}  // namespace huysync::backends::linux_ownership
