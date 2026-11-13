#include "card_reservation.hpp"

#include <cerrno>
#include <climits>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>

#include <poll.h>
#include <sys/eventfd.h>

#include "bus.hpp"
#include "posix/unique_fd.hpp"
#include "takeover_logic.hpp"

namespace huysync::backends::linux_ownership {
namespace {

constexpr const char* kInterface = "org.freedesktop.ReserveDevice1";
constexpr const char* kProperties = "org.freedesktop.DBus.Properties";
constexpr const char* kAppName = "HuygenSync";
constexpr std::int32_t kPriority = INT32_MAX;  // nobody outranks us while the daemon runs
constexpr std::uint64_t kCallTimeoutUs = 5'000'000;

int append_property(sd_bus_message* reply, const char* name) {
  if (std::strcmp(name, "Priority") == 0) return sd_bus_message_append(reply, "v", "i", kPriority);
  if (std::strcmp(name, "ApplicationName") == 0) return sd_bus_message_append(reply, "v", "s", kAppName);
  if (std::strcmp(name, "ApplicationDeviceName") == 0) return sd_bus_message_append(reply, "v", "s", "");
  return -ENOENT;
}

// Answers for every reserved card's object: we never give a card up on request, and we say who we are.
int on_message(sd_bus_message* m, void*, sd_bus_error* error) {
  if (sd_bus_message_is_method_call(m, kInterface, "RequestRelease") > 0) {
    return sd_bus_reply_method_return(m, "b", 0);
  }
  if (sd_bus_message_is_method_call(m, kProperties, "Get") > 0) {
    const char* iface = nullptr;
    const char* name = nullptr;
    if (sd_bus_message_read(m, "ss", &iface, &name) < 0) return -EINVAL;
    sd_bus_message* raw = nullptr;
    if (sd_bus_message_new_method_return(m, &raw) < 0) return -ENOMEM;
    const MessagePtr reply(raw);
    if (std::strcmp(iface, kInterface) != 0 || append_property(reply.get(), name) < 0) {
      return sd_bus_error_set(error, "org.freedesktop.DBus.Error.UnknownProperty", "no such property");
    }
    return sd_bus_send(nullptr, reply.get(), nullptr);
  }
  if (sd_bus_message_is_method_call(m, kProperties, "GetAll") > 0) {
    sd_bus_message* raw = nullptr;
    if (sd_bus_message_new_method_return(m, &raw) < 0) return -ENOMEM;
    const MessagePtr reply(raw);
    int r = sd_bus_message_open_container(reply.get(), 'a', "{sv}");
    for (const char* name : {"Priority", "ApplicationName", "ApplicationDeviceName"}) {
      if (r < 0) break;
      r = sd_bus_message_open_container(reply.get(), 'e', "sv");
      if (r >= 0) r = sd_bus_message_append(reply.get(), "s", name);
      if (r >= 0) r = append_property(reply.get(), name);
      if (r >= 0) r = sd_bus_message_close_container(reply.get());
    }
    if (r >= 0) r = sd_bus_message_close_container(reply.get());
    if (r < 0) return r;
    return sd_bus_send(nullptr, reply.get(), nullptr);
  }
  return 0;  // not ours: sd-bus answers UnknownMethod
}

class Reservations final : public CardReservations {
 public:
  explicit Reservations(sd_bus* bus) : bus_(bus), wake_(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK)) {
    thread_ = std::jthread([this](const std::stop_token& st) { loop(st); });
  }
  ~Reservations() override {
    thread_.request_stop();
    wake();
    thread_.join();
    // Closing the connection drops every name still held.
  }
  Reservations(const Reservations&) = delete;
  Reservations& operator=(const Reservations&) = delete;

  Status reserve(const std::string& card) override {
    const std::string name = reserve_bus_name(card);
    const std::string path = reserve_object_path(card);
    if (name.empty()) return Error{ErrorCode::kInvalidArgument, "not a sound card index"};
    const std::lock_guard lock(mutex_);
    if (held_.contains(card)) return {};
    // The object first, so the name never exists without something answering for it.
    sd_bus_slot* raw = nullptr;
    if (sd_bus_add_object(bus_.get(), &raw, path.c_str(), &on_message, nullptr) < 0) {
      return Error{ErrorCode::kIo, "cannot export the reservation object"};
    }
    SlotPtr slot(raw);
    int r = sd_bus_request_name(bus_.get(), name.c_str(), 0);
    if (r == -EEXIST) {
      if (auto s = ask_holder(name, path); !s) return s;
      r = sd_bus_request_name(bus_.get(), name.c_str(), SD_BUS_NAME_REPLACE_EXISTING);
    }
    if (r < 0 && r != -EALREADY) {
      return Error{ErrorCode::kBusy,
                   "sound card " + card + " is held by another program that did not let go"};
    }
    held_.emplace(card, std::move(slot));
    wake();
    return {};
  }

  Status release(const std::string& card) override {
    const std::string name = reserve_bus_name(card);
    if (name.empty()) return Error{ErrorCode::kInvalidArgument, "not a sound card index"};
    const std::lock_guard lock(mutex_);
    const auto it = held_.find(card);
    if (it == held_.end()) return {};
    const int r = sd_bus_release_name(bus_.get(), name.c_str());
    held_.erase(it);
    (void)sd_bus_flush(bus_.get());
    if (r < 0 && r != -ESRCH && r != -EADDRINUSE) {
      return Error{ErrorCode::kIo, "could not give back sound card " + card};
    }
    return {};
  }

 private:
  // Asks whoever holds `name` to release it. An answer of "no" is an error; "yes" means we may replace.
  Status ask_holder(const std::string& name, const std::string& path) {
    BusError error;
    sd_bus_message* raw_call = nullptr;
    if (sd_bus_message_new_method_call(bus_.get(), &raw_call, name.c_str(), path.c_str(), kInterface,
                                       "RequestRelease") < 0) {
      return Error{ErrorCode::kIo, "cannot build the release request"};
    }
    const MessagePtr call(raw_call);
    if (sd_bus_message_append(call.get(), "i", kPriority) < 0) {
      return Error{ErrorCode::kIo, "cannot build the release request"};
    }
    sd_bus_message* raw = nullptr;
    if (sd_bus_call(bus_.get(), call.get(), kCallTimeoutUs, error.get(), &raw) < 0) {
      // A holder that does not speak the protocol only holds the name; replacing it is what the protocol
      // prescribes, and it fails by itself if the holder did not allow replacement.
      return {};
    }
    const MessagePtr reply(raw);
    int yes = 0;
    if (sd_bus_message_read(reply.get(), "b", &yes) < 0 || yes == 0) {
      return Error{ErrorCode::kBusy, "the program holding the sound card refused to release it"};
    }
    return {};
  }

  void wake() noexcept {
    const std::uint64_t one = 1;
    [[maybe_unused]] const auto n = ::write(wake_.get(), &one, sizeof(one));
  }

  void loop(const std::stop_token& st) {
    while (!st.stop_requested()) {
      pollfd fds[2] = {{-1, 0, 0}, {wake_.get(), POLLIN, 0}};
      {
        const std::lock_guard lock(mutex_);
        while (sd_bus_process(bus_.get(), nullptr) > 0) {
        }
        fds[0].fd = sd_bus_get_fd(bus_.get());
        fds[0].events = static_cast<short>(sd_bus_get_events(bus_.get()));
      }
      ::poll(fds, 2, 1000);
      if ((fds[1].revents & POLLIN) != 0) {
        std::uint64_t v = 0;
        [[maybe_unused]] const auto n = ::read(wake_.get(), &v, sizeof(v));
      }
    }
  }

  BusPtr bus_;
  posix::UniqueFd wake_;
  std::mutex mutex_;  // every use of bus_
  std::map<std::string, SlotPtr> held_;
  std::jthread thread_;
};

}  // namespace

Result<std::unique_ptr<CardReservations>> connect_reservations(std::string_view address) {
  sd_bus* raw = nullptr;
  int r = 0;
  if (address.empty()) {
    r = sd_bus_open_user(&raw);
  } else {
    r = sd_bus_new(&raw);
    if (r >= 0) r = sd_bus_set_address(raw, std::string(address).c_str());
    if (r >= 0) r = sd_bus_set_bus_client(raw, 1);
    if (r >= 0) r = sd_bus_start(raw);
    if (r < 0 && raw != nullptr) {
      sd_bus_unref(raw);
      raw = nullptr;
    }
  }
  if (r < 0 || raw == nullptr) return Error{ErrorCode::kUnavailable, "no session D-Bus"};
  return std::unique_ptr<CardReservations>(std::make_unique<Reservations>(raw));
}

}  // namespace huysync::backends::linux_ownership
