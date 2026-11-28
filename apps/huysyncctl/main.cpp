// huysyncctl: scriptable control of huysyncd over its Unix socket (or the service's named pipe on Windows).
// Exit codes: 0 success, 1 the daemon reported an error, 2 usage, 3 cannot reach the daemon.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "huysync/config/paths.hpp"

#include "cli.hpp"
#include "render.hpp"
#if defined(_WIN32)
#include "winpipe/named_pipe_transport.hpp"  // UNTESTED on Windows: never compiled locally
#else
#include <unistd.h>

#include "huysync/util/system_clock.hpp"

#include "posix/unix_socket_transport.hpp"
#include "terminal.hpp"
#include "tune.hpp"
#endif
#if defined(HUYSYNC_HAVE_TUI)
#include "ui_app.hpp"
#endif

namespace {

using namespace huysync;
using api::Json;

#if defined(_WIN32)
using ControlClient = backends::winpipe::NamedPipeClient;
std::string default_socket() { return backends::winpipe::default_pipe_name(); }
bool stderr_is_terminal() { return false; }
#else
bool stderr_is_terminal() { return ::isatty(STDERR_FILENO) != 0; }
using ControlClient = backends::posix::UnixSocketClient;
std::string default_socket() {
  auto paths = config::make_xdg_paths(config::process_environment());
  if (!paths) return {};
  return ((*paths)->runtime_dir() / "huysync.sock").string();
}
#endif

class Session {
 public:
  Session(ControlClient c, Duration timeout, std::string zone = {})
      : client_(std::move(c)), timeout_(timeout), zone_(std::move(zone)) {}

  // Sends a request and returns its response, keeping any events that arrive meanwhile. `timeout`: how long
  // to wait for it (the session's reply timeout when unset).
  Result<Json> call(const std::string& method, const Json& params, std::optional<Duration> timeout = {}) {
    const int id = next_id_++;
    Json req{{"jsonrpc", "2.0"},
             {"huysync", api::kProtocolVersion},
             {"id", id},
             {"method", method},
             {"params", params}};
    if (!zone_.empty()) req["zone"] = zone_;
    if (auto s = client_.send(api::dump(req)); !s) return s.error();
    for (;;) {
      auto msg = client_.receive(timeout.value_or(timeout_));
      if (!msg) return msg.error();
      Json j = Json::parse(*msg, nullptr, false);
      if (j.is_discarded()) continue;
      if (j.contains("id") && j["id"] == id) return j;
      events_.push_back(std::move(j));
    }
  }
  void set_zone(std::string zone) { zone_ = std::move(zone); }
  [[nodiscard]] std::string zone() const { return zone_.empty() ? std::string("main") : zone_; }
  // Next notification (event or telemetry).
  Result<Json> next_notification(Duration timeout) {
    if (!events_.empty()) {
      Json j = std::move(events_.front());
      events_.erase(events_.begin());
      return j;
    }
    auto msg = client_.receive(timeout);
    if (!msg) return msg.error();
    Json j = Json::parse(*msg, nullptr, false);
    if (j.is_discarded()) return Error{ErrorCode::kParse, "malformed message from the daemon"};
    return j;
  }

 private:
  ControlClient client_;
  Duration timeout_;
  std::string zone_;  // empty: main
  int next_id_ = 1;
  std::vector<Json> events_;
};

int report_error(const Json& response) {
  const auto& e = response["error"];
  std::fprintf(stderr, "error: %s: %s\n", e["data"].value("kind", "error").c_str(),
               e.value("message", "").c_str());
  return 1;
}

constexpr Duration kAliveTimeout = std::chrono::seconds(30);

int wait_for_job(Session& s, const Json& start, const ctl::GlobalOptions& g) {
  const auto job = start["result"]["job"];
  for (;;) {
    auto ev = s.next_notification(from_seconds(g.timeout_s));
    if (!ev && ev.error().code == ErrorCode::kTimeout) {
      // A job may run for longer than one reply timeout without an event (a calibration of several
      // speakers): that is not a failure as long as the daemon still answers. It may answer slowly while it
      // works (a loaded machine, a sanitizer build), so the question gets more time than one reply
      // timeout: only a daemon that says nothing for kAliveTimeout, or has gone, ends the wait.
      if (auto alive = s.call("status", Json::object(), std::max(from_seconds(g.timeout_s), kAliveTimeout));
          alive)
        continue;
    }
    if (!ev) {
      std::fprintf(stderr, "error: %s while waiting for job %s\n", ev.error().describe().c_str(),
                   job.dump().c_str());
      return 1;
    }
    const auto& p = (*ev)["params"];
    if ((*ev).value("method", "") != "event" || p.value("type", "") != "job" || p["job"] != job) continue;
    const auto state = p.value("state", "");
    if (state == "done") {
      const std::string kind = p.value("kind", "");
      if (!p.contains("result")) {  // a Bluetooth operation: it has an outcome, not a report
        std::cout << (g.json ? api::dump(p) : p.value("op", "job") + " " + p.value("address", "") + ": done")
                  << "\n";
        return 0;
      }
      if (kind == "room") {
        const Json proposal = p["result"].value("proposal", Json::object());
        std::cout << (g.json ? api::dump(p["result"]) : ctl::render("room.proposal", proposal)) << "\n";
        return 0;
      }
      const char* shape = kind == "takeover" || kind == "release" ? "ownership.get" : "calibration.report";
      std::cout << (g.json ? api::dump(p["result"]) : ctl::render(shape, p["result"])) << "\n";
      return 0;
    }
    if (state == "failed" || state == "cancelled") {
      std::fprintf(stderr, "error: job %s %s: %s\n", job.dump().c_str(), state.c_str(),
                   p.value("message", "").c_str());
      return 1;
    }
  }
}

int top(Session& s, bool once) {
  auto sub = s.call("telemetry.subscribe", Json{{"rate_hz", 5}});
  if (!sub) return 3;
  if (sub->contains("error")) return report_error(*sub);
  for (;;) {
    auto n = s.next_notification(std::chrono::seconds(5));
    if (!n) {
      std::fprintf(stderr, "error: %s\n", n.error().describe().c_str());
      return 3;
    }
    if ((*n).value("method", "") != "telemetry") continue;
    if (!once) std::cout << "\x1b[H\x1b[2J";
    std::cout << ctl::render_dashboard((*n)["params"]) << std::flush;
    if (once) return 0;
  }
}

#if defined(_WIN32)
int tune(Session&) {
  std::fprintf(stderr, "huysyncctl: tune is not available on Windows yet\n");
  return 2;
}
#else
// Sends what the model has due and tells it how each request went. False when the daemon is gone.
bool send_due(Session& s, ctl::TuneModel& model, std::int64_t now_ms) {
  for (const auto& req : model.take_requests(now_ms)) {
    auto r = s.call(req.method, req.params);
    if (!r) return false;
    model.on_reply(req, r->contains("error") ? (*r)["error"].value("message", "refused") : std::string(),
                   now_ms);
  }
  return true;
}

int tune(Session& s) {
  auto sub = s.call("telemetry.subscribe", Json{{"rate_hz", 10}});
  if (!sub) return 3;
  if (sub->contains("error")) return report_error(*sub);
  auto term = ctl::Terminal::open();
  if (!term) {
    std::fprintf(stderr, "huysyncctl: %s\n", term.error().message.c_str());
    return 2;
  }
  const bool color = std::getenv("NO_COLOR") == nullptr;
  const util::SystemClock clock;
  auto now_ms = [&] { return static_cast<std::int64_t>(to_ms(clock.now().time_since_epoch())); };
  ctl::TuneModel model;
  std::string lost;
  while (!model.quit() && !(*term)->closed()) {
    for (const auto key : ctl::decode_keys((*term)->read_keys(std::chrono::milliseconds(15))))
      model.on_key(key);
    if (!send_due(s, model, now_ms())) {
      lost = "the daemon stopped answering";
      break;
    }
    auto n = s.next_notification(std::chrono::milliseconds(15));
    if (!n && n.error().code != ErrorCode::kTimeout) {
      lost = n.error().describe();
      break;
    }
    if (n && (*n).value("method", "") == "telemetry") model.update((*n)["params"], now_ms());
    const auto size = (*term)->size();
    (*term)->draw(ctl::render_tune(model, size.cols, size.rows, color));
  }
  (*term).reset();  // the terminal is back to normal before anything is printed
  if (lost.empty()) {
    for (const auto& req : model.closing_requests()) {
      auto r = s.call(req.method, req.params);
      if (!r || r->contains("error")) {
        std::fprintf(stderr, "huysyncctl: could not put back %s: %s\n", req.method.c_str(),
                     r ? (*r)["error"].value("message", "refused").c_str() : r.error().describe().c_str());
      }
    }
  }
  if (!lost.empty()) {
    std::fprintf(stderr, "huysyncctl: %s\n", lost.c_str());
    return 3;
  }
  for (const auto& o : model.outputs()) std::printf("%-34s lag %.0f ms\n", o.id.c_str(), o.shown_ms());
  return 0;
}
#endif

#if defined(HUYSYNC_HAVE_TUI)
class SessionLink final : public ctl::UiLink {
 public:
  explicit SessionLink(Session& s) : s_(s) {}
  Result<Json> call(const std::string& method, const Json& params) override {
    return s_.call(method, params);
  }
  Result<Json> next_notification(Duration timeout) override { return s_.next_notification(timeout); }
  void set_zone(const std::string& zone) override { s_.set_zone(zone == "main" ? std::string() : zone); }

 private:
  Session& s_;
};

int ui(Session& s, const std::string& theme) {
  SessionLink link(s);
  const char* env = std::getenv("HUYSYNC_THEME");
  const std::string chosen = !theme.empty()                               ? theme
                             : env != nullptr && ctl::valid_ui_theme(env) ? env
                                                                          : "auto";
  return ctl::run_ui(link, util::SystemClock(), s.zone(), chosen);
}
#else
int ui(Session&, const std::string&) {
  std::fprintf(stderr, "huysyncctl: ui is not available in this build\n");
  return 2;
}
#endif

int diagnose(Session& s, const std::string& out) {
  Json bundle = Json::object();
  for (const char* m :
       {"engine.status", "device.list", "group.list", "config.get", "calibration.report", "source.list"}) {
    auto r = s.call(m, Json::object());
    bundle[m] = r ? *r : Json{{"error", r.error().describe()}};
  }
  Json frames = Json::array();
  if (auto sub = s.call("telemetry.subscribe", Json{{"rate_hz", 10}}); sub && !sub->contains("error")) {
    while (frames.size() < 10) {
      auto n = s.next_notification(std::chrono::seconds(3));
      if (!n) break;
      if ((*n).value("method", "") == "telemetry") frames.push_back((*n)["params"]);
    }
  }
  bundle["telemetry"] = frames;
  const std::string text = bundle.dump(2, ' ', false, Json::error_handler_t::replace);
  if (out.empty()) {
    std::cout << text << "\n";
  } else {
    std::ofstream f(out);
    f << text << "\n";
    if (!f) {
      std::fprintf(stderr, "error: cannot write %s\n", out.c_str());
      return 1;
    }
    std::fprintf(stderr, "diagnostics written to %s\n", out.c_str());
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string_view> args(argv + 1, argv + argc);
  std::size_t first = 0;
  auto g = ctl::parse_globals(args, first);
  if (!g) {
    std::fprintf(stderr, "huysyncctl: %s\n%s", g.error().message.c_str(), ctl::usage().c_str());
    return 2;
  }
  auto cmd = ctl::parse_command(std::span<const std::string_view>(args).subspan(first));
  if (!cmd) {
    std::fprintf(stderr, "huysyncctl: %s\n%s", cmd.error().message.c_str(), ctl::usage().c_str());
    return 2;
  }
  if (cmd->kind == ctl::Command::Kind::kHelp) {
    std::fputs(ctl::usage().c_str(), stdout);
    return 0;
  }
  const std::string path = g->socket.empty() ? default_socket() : g->socket;
  auto client = ControlClient::connect(path);
  if (!client) {
    if (cmd->method == "system.doctor") {
      // The first thing doctor checks is the one it cannot ask the daemon about.
      std::cout << ctl::render("system.doctor", ctl::daemon_absent(path, client.error().message)) << "\n";
      return 1;
    }
    std::fprintf(stderr, "huysyncctl: %s (is huysyncd running?)\n", client.error().message.c_str());
    return 3;
  }
  Session s(std::move(client).value(), from_seconds(g->timeout_s), g->zone);
  if (cmd->kind == ctl::Command::Kind::kTop) return top(s, cmd->out_file == "once");
  if (cmd->kind == ctl::Command::Kind::kTune) return tune(s);
  if (cmd->kind == ctl::Command::Kind::kUi) return ui(s, cmd->theme);
  if (cmd->kind == ctl::Command::Kind::kDiagnose) return diagnose(s, cmd->out_file);

  // Adding a speaker waits for its device to open (a Bluetooth link can take a moment); the daemon goes
  // on answering everyone else meanwhile. On a terminal, say what is happening.
  if (cmd->method == "group.add" && !g->json && stderr_is_terminal())
    std::fprintf(stderr, "joining %s ...\n", cmd->params.value("id", std::string()).c_str());
  auto r = s.call(cmd->method, cmd->params);
  if (!r) {
    std::fprintf(stderr, "huysyncctl: %s\n", r.error().describe().c_str());
    return 3;
  }
  if (r->contains("error")) return report_error(*r);
  if (cmd->method == "system.doctor" && !g->json) {
    std::cout << ctl::render(cmd->method, (*r)["result"]) << "\n";
    return (*r)["result"].value("ok", false) ? 0 : 1;
  }
  if (cmd->wait_for_job) return wait_for_job(s, *r, *g);
  std::cout << (g->json ? api::dump((*r)["result"]) : ctl::render(cmd->method, (*r)["result"])) << "\n";
  return 0;
}
