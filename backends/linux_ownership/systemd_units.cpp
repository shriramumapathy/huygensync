#include "systemd_units.hpp"

#include <chrono>
#include <cstdlib>

#include "bus.hpp"
#include "takeover_logic.hpp"

namespace huysync::backends::linux_ownership {
namespace {

constexpr const char* kDest = "org.freedesktop.systemd1";
constexpr const char* kPath = "/org/freedesktop/systemd1";
constexpr const char* kManager = "org.freedesktop.systemd1.Manager";
constexpr auto kJobTimeout = std::chrono::seconds(20);

BusPtr open_bus(Manager m) {
  sd_bus* raw = nullptr;
  const int r = m == Manager::kUser ? sd_bus_open_user(&raw) : sd_bus_open_system(&raw);
  return BusPtr(r < 0 ? nullptr : raw);
}

struct JobWatch {
  std::string job;     // object path of the job we started
  std::string result;  // filled when it is removed
  bool done = false;
};

int on_job_removed(sd_bus_message* m, void* user, sd_bus_error*) {
  auto* w = static_cast<JobWatch*>(user);
  std::uint32_t id = 0;
  const char* job = nullptr;
  const char* unit = nullptr;
  const char* result = nullptr;
  if (sd_bus_message_read(m, "uoss", &id, &job, &unit, &result) < 0) return 0;
  if (!w->job.empty() && w->job == job) {
    w->result = result;
    w->done = true;
  }
  return 0;
}

}  // namespace

Status SystemdUnits::run(const char* method, const std::string& unit) {
  const BusPtr bus = open_bus(manager_);
  if (!bus) return Error{ErrorCode::kUnavailable, "cannot reach systemd over D-Bus"};
  JobWatch watch;
  sd_bus_slot* raw_slot = nullptr;
  if (sd_bus_match_signal(bus.get(), &raw_slot, kDest, kPath, kManager, "JobRemoved", &on_job_removed,
                          &watch) < 0) {
    return Error{ErrorCode::kUnavailable, "cannot watch systemd jobs"};
  }
  const SlotPtr slot(raw_slot);
  {
    BusError ignored;  // without Subscribe systemd sends no job signals; failing here only costs the wait
    (void)sd_bus_call_method(bus.get(), kDest, kPath, kManager, "Subscribe", ignored.get(), nullptr, "");
  }
  BusError error;
  sd_bus_message* raw = nullptr;
  if (sd_bus_call_method(bus.get(), kDest, kPath, kManager, method, error.get(), &raw, "ss", unit.c_str(),
                         "replace") < 0) {
    return Error{ErrorCode::kPermission, explain_unit_error(unit, error.name(), error.message())};
  }
  const MessagePtr reply(raw);
  const char* job = nullptr;
  if (sd_bus_message_read(reply.get(), "o", &job) < 0)
    return Error{ErrorCode::kIo, "unexpected reply from systemd"};
  watch.job = job;

  const auto deadline = clock_.now() + kJobTimeout;
  while (!watch.done) {
    const int r = sd_bus_process(bus.get(), nullptr);
    if (r < 0) return Error{ErrorCode::kIo, "lost the connection to systemd"};
    if (r > 0) continue;
    const auto left = deadline - clock_.now();
    if (left <= Duration::zero())
      return Error{ErrorCode::kTimeout, unit + " did not finish changing state in time"};
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(left).count();
    if (sd_bus_wait(bus.get(), static_cast<std::uint64_t>(us)) < 0) {
      return Error{ErrorCode::kIo, "lost the connection to systemd"};
    }
  }
  if (watch.result != "done" && watch.result != "skipped") {
    return Error{ErrorCode::kIo, "systemd reported '" + watch.result + "' for " + unit};
  }
  return {};
}

bool SystemdUnits::installed(const std::string& unit) {
  const BusPtr bus = open_bus(manager_);
  if (!bus) return false;
  BusError error;
  sd_bus_message* raw = nullptr;
  if (sd_bus_call_method(bus.get(), kDest, kPath, kManager, "GetUnitFileState", error.get(), &raw, "s",
                         unit.c_str()) < 0) {
    return false;
  }
  const MessagePtr reply(raw);
  const char* state = nullptr;
  return sd_bus_message_read(reply.get(), "s", &state) >= 0 && state != nullptr &&
         std::string_view(state) != "masked";
}

bool SystemdUnits::active(const std::string& unit) {
  const BusPtr bus = open_bus(manager_);
  if (!bus) return false;
  BusError error;
  sd_bus_message* raw = nullptr;
  if (sd_bus_call_method(bus.get(), kDest, kPath, kManager, "GetUnit", error.get(), &raw, "s", unit.c_str()) <
      0) {
    return false;  // not loaded: not running
  }
  const MessagePtr reply(raw);
  const char* path = nullptr;
  if (sd_bus_message_read(reply.get(), "o", &path) < 0) return false;
  BusError e2;
  char* state = nullptr;
  if (sd_bus_get_property_string(bus.get(), kDest, path, "org.freedesktop.systemd1.Unit", "ActiveState",
                                 e2.get(), &state) < 0) {
    return false;
  }
  const std::string s = state != nullptr ? state : "";
  std::free(state);  // NOLINT: allocated by sd-bus with malloc
  return s == "active" || s == "activating" || s == "reloading";
}

bool SystemdUnits::name_has_owner(const std::string& name) {
  const BusPtr bus = open_bus(manager_);
  if (!bus) return false;
  BusError error;
  sd_bus_message* raw = nullptr;
  if (sd_bus_call_method(bus.get(), "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                         "NameHasOwner", error.get(), &raw, "s", name.c_str()) < 0) {
    return false;
  }
  const MessagePtr reply(raw);
  int yes = 0;
  return sd_bus_message_read(reply.get(), "b", &yes) >= 0 && yes != 0;
}

}  // namespace huysync::backends::linux_ownership
