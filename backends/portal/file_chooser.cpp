#include "file_chooser.hpp"

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <thread>

#include <systemd/sd-bus.h>

#include "portal_logic.hpp"

namespace huysync::backends::portal {
namespace {

constexpr std::uint64_t kWaitUs = 250'000;  // how often a waiting dialog checks for the daemon stopping

struct Bus {
  sd_bus* p = nullptr;
  ~Bus() { sd_bus_flush_close_unref(p); }
};
struct Message {
  sd_bus_message* p = nullptr;
  ~Message() { sd_bus_message_unref(p); }
};
struct Slot {
  sd_bus_slot* p = nullptr;
  ~Slot() { sd_bus_slot_unref(p); }
};
struct BusError {
  sd_bus_error e{};
  ~BusError() { sd_bus_error_free(&e); }
};

Error bus_error(const char* what, int r, const BusError& e) {
  std::string m = std::string(what) + ": ";
  m += e.e.message != nullptr ? e.e.message : std::string("error ") + std::to_string(-r);
  return Error{ErrorCode::kUnavailable, m};
}

// What the portal said on the request's Response signal.
struct Answer {
  bool done = false;
  Result<std::string> result = Error{ErrorCode::kInternal, "no answer"};
};

int on_response(sd_bus_message* m, void* data, sd_bus_error*) {
  auto* a = static_cast<Answer*>(data);
  a->done = true;
  std::uint32_t code = 2;
  if (sd_bus_message_read(m, "u", &code) < 0) {
    a->result = Error{ErrorCode::kInternal, "the file chooser's answer could not be read"};
    return 0;
  }
  if (code == 1) {
    a->result = Error{ErrorCode::kCancelled, "no file was chosen"};
    return 0;
  }
  if (code != 0) {
    a->result = Error{ErrorCode::kUnavailable, "the file chooser failed"};
    return 0;
  }
  // a{sv}: the entry "uris" holds an array of strings.
  if (sd_bus_message_enter_container(m, 'a', "{sv}") < 0) return 0;
  while (sd_bus_message_enter_container(m, 'e', "sv") > 0) {
    const char* key = nullptr;
    if (sd_bus_message_read(m, "s", &key) < 0) return 0;
    if (std::string_view(key) == "uris" && sd_bus_message_enter_container(m, 'v', "as") > 0) {
      if (sd_bus_message_enter_container(m, 'a', "s") > 0) {
        const char* uri = nullptr;
        if (sd_bus_message_read(m, "s", &uri) > 0) {
          if (auto path = path_from_uri(uri))
            a->result = *path;
          else
            a->result = Error{ErrorCode::kUnsupported, "that file is not on this computer"};
        }
        sd_bus_message_exit_container(m);
      }
      sd_bus_message_exit_container(m);
    } else {
      sd_bus_message_skip(m, "v");
    }
    sd_bus_message_exit_container(m);
  }
  sd_bus_message_exit_container(m);
  return 0;
}

// Appends {key: variant} to an open a{sv}.
template <typename... T>
int add_option(sd_bus_message* m, const char* key, const char* sig, T... v) {
  int r = sd_bus_message_open_container(m, 'e', "sv");
  if (r >= 0) r = sd_bus_message_append(m, "s", key);
  if (r >= 0) r = sd_bus_message_open_container(m, 'v', sig);
  if (r >= 0) r = sd_bus_message_append(m, sig, v...);
  if (r >= 0) r = sd_bus_message_close_container(m);
  if (r >= 0) r = sd_bus_message_close_container(m);
  return r;
}

Result<std::string> open_file(const std::string& title, bool video, std::uint64_t serial,
                              std::stop_token stop) {
  Bus bus;
  BusError err;
  int r = sd_bus_open_user(&bus.p);
  if (r < 0) return bus_error("no session bus", r, err);
  const char* unique = nullptr;
  if ((r = sd_bus_get_unique_name(bus.p, &unique)) < 0) return bus_error("session bus", r, err);
  const std::string token = "huysync" + std::to_string(serial);
  const std::string path = request_path(unique, token);

  // Listen before asking, so the answer cannot come first.
  Answer answer;
  Slot slot;
  r = sd_bus_match_signal(bus.p, &slot.p, "org.freedesktop.portal.Desktop", path.c_str(),
                          "org.freedesktop.portal.Request", "Response", on_response, &answer);
  if (r < 0) return bus_error("file chooser", r, err);

  Message call;
  r = sd_bus_message_new_method_call(bus.p, &call.p, "org.freedesktop.portal.Desktop",
                                     "/org/freedesktop/portal/desktop", "org.freedesktop.portal.FileChooser",
                                     "OpenFile");
  if (r >= 0) r = sd_bus_message_append(call.p, "ss", "", title.c_str());
  if (r >= 0) r = sd_bus_message_open_container(call.p, 'a', "{sv}");
  if (r >= 0) r = add_option(call.p, "handle_token", "s", token.c_str());
  if (r >= 0) r = add_option(call.p, "modal", "b", 1);
  // One filter: sound files, by their MIME type (0: a glob, 1: a MIME type).
  if (r >= 0) r = sd_bus_message_open_container(call.p, 'e', "sv");
  if (r >= 0) r = sd_bus_message_append(call.p, "s", "filters");
  if (r >= 0) r = sd_bus_message_open_container(call.p, 'v', "a(sa(us))");
  if (r >= 0)
    r = video ? sd_bus_message_append(call.p, "a(sa(us))", 1, "Videos", 1, 1, "video/*")
              : sd_bus_message_append(call.p, "a(sa(us))", 1, "Sound files", 1, 1, "audio/*");
  if (r >= 0) r = sd_bus_message_close_container(call.p);
  if (r >= 0) r = sd_bus_message_close_container(call.p);
  if (r >= 0) r = sd_bus_message_close_container(call.p);
  if (r < 0) return bus_error("file chooser", r, err);
  Message reply;
  r = sd_bus_call(bus.p, call.p, 0, &err.e, &reply.p);
  if (r < 0) return bus_error("no file chooser (is xdg-desktop-portal running?)", r, err);

  // The dialog stays open until the person chooses or closes it; the daemon stopping ends the wait.
  while (!answer.done && !stop.stop_requested()) {
    r = sd_bus_process(bus.p, nullptr);
    if (r < 0) return bus_error("file chooser", r, err);
    if (r == 0) (void)sd_bus_wait(bus.p, kWaitUs);
  }
  if (!answer.done) return Error{ErrorCode::kCancelled, "the daemon is stopping"};
  return answer.result;
}

class PortalFileChooser final : public api::FilePicker {
 public:
  PortalFileChooser() : worker_([this](std::stop_token stop) { run(stop); }) {}
  ~PortalFileChooser() override {
    worker_.request_stop();
    wake_.notify_all();
  }

  void pick(const std::string& title, Kind kind, std::function<void(Result<std::string>)> done) override {
    {
      const std::lock_guard l(mutex_);
      if (!job_ && !busy_) {
        job_ = Job{title, kind == Kind::kVideo, std::move(done)};
        wake_.notify_all();
        return;
      }
    }
    done(Error{ErrorCode::kAlreadyExists, "a file chooser is open already"});
  }

 private:
  struct Job {
    std::string title;
    bool video = false;
    std::function<void(Result<std::string>)> done;
  };

  void run(std::stop_token stop) {
    std::uint64_t serial = 0;
    for (;;) {
      Job job;
      {
        std::unique_lock l(mutex_);
        wake_.wait(l, [&] { return job_.has_value() || stop.stop_requested(); });
        if (stop.stop_requested()) return;
        job = std::move(*job_);
        job_.reset();
        busy_ = true;
      }
      auto result = open_file(job.title, job.video, ++serial, stop);
      {
        const std::lock_guard l(mutex_);
        busy_ = false;
      }
      if (stop.stop_requested()) return;  // the daemon is going: nobody is left to answer
      job.done(std::move(result));
    }
  }

  std::mutex mutex_;
  std::condition_variable wake_;
  std::optional<Job> job_;
  bool busy_ = false;
  std::jthread worker_;  // last: started once everything it uses exists, stopped first
};

}  // namespace

std::unique_ptr<api::FilePicker> make_file_chooser() { return std::make_unique<PortalFileChooser>(); }

}  // namespace huysync::backends::portal
