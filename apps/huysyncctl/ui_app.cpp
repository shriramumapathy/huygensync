#include "ui_app.hpp"

#include <array>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>

#include <ftxui/component/component.hpp>
#include <ftxui/component/event.hpp>
#include <ftxui/component/loop.hpp>
#include <ftxui/component/screen_interactive.hpp>
#include <ftxui/screen/terminal.hpp>
#include <poll.h>
#include <sys/signalfd.h>
#include <unistd.h>

#include "posix/unique_fd.hpp"
#include "ui_view.hpp"

namespace huysync::ctl {
namespace {

using api::Json;

constexpr int kTelemetryHz = 12;

// Signals that would end the process are held back and read from a descriptor instead, so the loop ends
// in order: the terminal is put back and the daemon is told to undo what this interface set up.
class SignalWatch {
 public:
  SignalWatch() {
    sigset_t mask;
    sigemptyset(&mask);
    for (const int sig : {SIGINT, SIGTERM, SIGHUP, SIGQUIT}) sigaddset(&mask, sig);
    blocked_ = ::sigprocmask(SIG_BLOCK, &mask, &old_mask_) == 0;
    if (blocked_) fd_ = backends::posix::UniqueFd(::signalfd(-1, &mask, SFD_CLOEXEC | SFD_NONBLOCK));
  }
  ~SignalWatch() {
    if (blocked_) ::sigprocmask(SIG_SETMASK, &old_mask_, nullptr);
  }
  SignalWatch(const SignalWatch&) = delete;
  SignalWatch& operator=(const SignalWatch&) = delete;

  // True from the first of those signals on. Reading takes the signal off the process, so it does not
  // strike when the mask is put back: what follows the loop still runs.
  [[nodiscard]] bool raised() {
    signalfd_siginfo info{};
    if (fd_.valid() && ::read(fd_.get(), &info, sizeof(info)) == static_cast<ssize_t>(sizeof(info)))
      raised_ = true;
    return raised_;
  }

 private:
  sigset_t old_mask_{};
  bool blocked_ = false;
  bool raised_ = false;
  backends::posix::UniqueFd fd_;
};

std::string refusal(const Json& response) {
  if (!response.contains("error") || !response["error"].is_object()) return {};
  return json_text(response["error"], "message", "refused");
}

// Sends what the model has due and tells it how each request went. False when the daemon is gone.
bool send_due(UiLink& link, UiModel& model, std::int64_t now_ms, bool& sent) {
  for (const auto& req : model.take_requests(now_ms)) {
    auto r = link.call(req.method, req.params);
    if (!r) return false;
    const std::string why = refusal(*r);
    model.on_reply(req, why, now_ms);
    if (why.empty() && r->contains("result")) model.on_result(req, (*r)["result"]);
    sent = true;
  }
  return true;
}

// Leaves the zone shown for `zone`: what this interface set up there is put back, its telemetry stops,
// and the next zone's starts. A zone that does not exist is refused and the old one stays.
bool switch_zone(UiLink& link, UiModel& model, const std::string& zone) {
  const std::string old = model.zone();
  link.set_zone(zone);
  auto sub = link.call("telemetry.subscribe", Json{{"rate_hz", kTelemetryHz}, {"spectrum", true}});
  if (!sub) return false;
  if (const std::string why = refusal(*sub); !why.empty()) {
    link.set_zone(old);
    model.zone_refused(zone, why);
    return true;
  }
  link.set_zone(old);
  for (const auto& req : model.closing_requests()) (void)link.call(req.method, req.params);
  (void)link.call("telemetry.unsubscribe", Json::object());
  link.set_zone(zone);
  model.enter_zone(zone);
  return true;
}

// The loop itself. Returns why the daemon was lost, or nothing when the interface was closed.
std::string interact(UiLink& link, const util::Clock& clock, UiModel& model, const std::string& theme) {
  const auto now_ms = [&clock] { return static_cast<std::int64_t>(to_ms(clock.now().time_since_epoch())); };
  const bool colour = std::getenv("NO_COLOR") == nullptr;
  Palette palette(colour, theme);
  SignalWatch signals;
  UiHits hits;
  // HUYSYNC_UI_TRACE=FILE: every input as it arrives, escaped, and why the loop ended. For finding out what
  // a terminal sends (a reply to a query reads as keys if it is not recognised).
  std::FILE* trace = nullptr;
  if (const char* path = std::getenv("HUYSYNC_UI_TRACE"); path != nullptr && *path != '\0')
    trace = std::fopen(path, "w");
  const auto note = [&](std::string_view what, std::string_view input) {
    if (trace == nullptr) return;
    std::string shown;
    for (const char ch : input) {
      const auto c = static_cast<unsigned char>(ch);
      if (c < 0x20 || c == 0x7f) {
        char hex[8];
        std::snprintf(hex, sizeof(hex), "\\x%02x", c);
        shown += hex;
      } else {
        shown += static_cast<char>(c);
      }
    }
    std::fprintf(trace, "%.*s %s\n", static_cast<int>(what.size()), what.data(), shown.c_str());
    std::fflush(trace);
  };
  auto screen = ftxui::ScreenInteractive::Fullscreen();
  screen.ForceHandleCtrlC(false);  // Ctrl-C is a key here: the model ends the loop
  auto root = ftxui::CatchEvent(ftxui::Renderer([&] {
                                  hits.width = ftxui::Terminal::Size().dimx;
                                  return render_ui(model, palette, hits);
                                }),
                                [&](ftxui::Event event) {
                                  if (event.is_mouse()) {
                                    on_mouse(model, hits, event.mouse());
                                  } else if (event != ftxui::Event::Custom) {
                                    note("input", event.input());
                                    model.on_input(event.input());
                                  }
                                  return true;
                                });
  ftxui::Loop loop(&screen, root);
  while (!loop.HasQuitted() && !model.quit() && !signals.raised()) {
    loop.RunOnce();
    bool changed = false;
    if (!send_due(link, model, now_ms(), changed)) return "the daemon stopped answering";
    if (auto t = model.take_theme()) {
      palette = Palette(colour, *t);
      changed = true;
    }
    if (auto zone = model.take_zone()) {
      if (!switch_zone(link, model, *zone)) return "the daemon stopped answering";
      changed = true;
    }
    auto n = link.next_notification(std::chrono::milliseconds(15));
    if (!n && n.error().code != ErrorCode::kTimeout) return n.error().describe();
    if (n && json_text(*n, "method") == "telemetry" && n->contains("params")) {
      model.update((*n)["params"], now_ms());
      changed = true;
    } else if (n && json_text(*n, "method") == "event" && n->contains("params")) {
      model.on_event((*n)["params"]);
      changed = true;
    }
    if (changed) screen.PostEvent(ftxui::Event::Custom);  // draw again
  }
  return {};
}

}  // namespace

int run_ui(UiLink& link, const util::Clock& clock, const std::string& zone, const std::string& theme) {
  if (::isatty(STDIN_FILENO) == 0 || ::isatty(STDOUT_FILENO) == 0) {
    std::fprintf(stderr, "huysyncctl: this command needs a terminal\n");
    return 2;
  }
  auto sub = link.call("telemetry.subscribe", Json{{"rate_hz", kTelemetryHz}, {"spectrum", true}});
  if (!sub) {
    std::fprintf(stderr, "huysyncctl: %s\n", sub.error().describe().c_str());
    return 3;
  }
  if (const std::string why = refusal(*sub); !why.empty()) {
    std::fprintf(stderr, "error: %s\n", why.c_str());
    return 1;
  }
  UiModel model;
  if (zone != "main") model.enter_zone(zone);
  // The keys of the dashboard's actions, as set in any interface. An older daemon has none: the defaults
  // stay.
  const ctl::TuneRequest keys{"shortcuts.get", Json::object()};
  if (auto r = link.call(keys.method, keys.params); r && r->contains("result"))
    model.on_result(keys, (*r)["result"]);
  const std::string lost = interact(link, clock, model, theme);  // the terminal is back to normal after this
  if (!lost.empty()) {
    std::fprintf(stderr, "huysyncctl: %s\n", lost.c_str());
    return 3;
  }
  for (const auto& req : model.closing_requests()) {
    auto r = link.call(req.method, req.params);
    const std::string why = r ? refusal(*r) : r.error().describe();
    if (!why.empty())
      std::fprintf(stderr, "huysyncctl: could not put back %s: %s\n", req.method.c_str(), why.c_str());
  }
  return 0;
}

}  // namespace huysync::ctl
