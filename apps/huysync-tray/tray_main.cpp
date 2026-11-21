// huysync-tray: the desktop's media controls and a tray icon for HuygenSync. A client of huysyncd's Unix
// socket like huysyncctl; started with the desktop session (packaging/autostart/huysync-tray.desktop). It
// keeps running while the daemon is away and connects when it comes back.
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "huysync/api/protocol.hpp"
#include "huysync/config/paths.hpp"

#include "posix/unix_socket_transport.hpp"
#include "tray_bus.hpp"
#include "tray_model.hpp"

namespace {

using huysync::Duration;
using huysync::Result;
using huysync::api::Json;
using namespace std::chrono_literals;
namespace posix = huysync::backends::posix;
namespace tray = huysync::tray;

constexpr Duration kCallTimeout = 2s;
constexpr Duration kRetry = 2s;

std::string default_socket() {
  auto paths = huysync::config::make_xdg_paths(huysync::config::process_environment());
  if (!paths) return {};
  return ((*paths)->runtime_dir() / "huysync.sock").string();
}

// One connection to the daemon: requests with their replies, and the notifications that come between.
class Link {
 public:
  explicit Link(posix::UnixSocketClient c) : client_(std::move(c)) {}
  Result<Json> call(const std::string& method, const Json& params) {
    const int id = next_id_++;
    const Json req{{"jsonrpc", "2.0"},
                   {"huysync", huysync::api::kProtocolVersion},
                   {"id", id},
                   {"method", method},
                   {"params", params}};
    if (auto s = client_.send(huysync::api::dump(req)); !s) return s.error();
    for (;;) {
      auto msg = client_.receive(kCallTimeout);
      if (!msg) return msg.error();
      Json j = Json::parse(*msg, nullptr, false);
      if (j.is_discarded()) continue;
      if (j.contains("id") && j["id"] == id) return j;
      pending_.push_back(std::move(j));
    }
  }
  // The next notification, waiting up to `timeout`; an empty object when there is none yet.
  Result<Json> next(Duration timeout) {
    if (!pending_.empty()) {
      Json j = std::move(pending_.front());
      pending_.erase(pending_.begin());
      return j;
    }
    auto msg = client_.receive(timeout);
    if (!msg) {
      if (msg.error().code == huysync::ErrorCode::kTimeout) return Json::object();
      return msg.error();
    }
    Json j = Json::parse(*msg, nullptr, false);
    return j.is_discarded() ? Json::object() : j;
  }

 private:
  posix::UnixSocketClient client_;
  int next_id_ = 1;
  std::vector<Json> pending_;
};

std::optional<Link> connect(const std::string& path, tray::TrayModel& model) {
  auto c = posix::UnixSocketClient::connect(path);
  if (!c) return std::nullopt;
  Link link(std::move(*c));
  auto sub = link.call("telemetry.subscribe", Json{{"rate_hz", 2}});
  if (!sub || sub->contains("error")) return std::nullopt;
  if (auto s = link.call("scene.list", Json::object()); s && s->contains("result")) {
    std::vector<std::string> names;
    for (const auto& x : (*s)["result"].value("scenes", Json::array())) names.push_back(x.value("name", ""));
    model.set_scenes(std::move(names));
  }
  return link;
}

}  // namespace

int main(int argc, char** argv) {
  std::string socket;
  for (int i = 1; i < argc; ++i) {
    const std::string_view a(argv[i]);
    if (a == "--socket" && i + 1 < argc) {
      socket = argv[++i];
    } else {
      std::fprintf(stderr, "usage: huysync-tray [--socket PATH]\n");
      return 2;
    }
  }
  if (socket.empty()) socket = default_socket();
  tray::TrayModel model;
  auto bus = tray::TrayBus::open(model);
  if (!bus) {
    std::fprintf(stderr, "huysync-tray: %s\n", bus.error().message.c_str());
    return 1;
  }
  tray::TrayBus& b = **bus;
  std::optional<Link> link;
  auto next_try = std::chrono::steady_clock::now();
  while (!b.quit_requested) {
    if (!link && std::chrono::steady_clock::now() >= next_try) {
      link = connect(socket, model);
      model.set_connected(link.has_value());
      b.changed();
      next_try = std::chrono::steady_clock::now() + kRetry;
    }
    b.wait(link ? 20ms : 250ms);
    if (!link) {
      b.requests.clear();  // nothing to send them to; the controls say so (disabled)
      continue;
    }
    bool lost = false;
    while (!b.requests.empty() && !lost) {
      const tray::Request r = std::move(b.requests.front());
      b.requests.pop_front();
      lost = !link->call(r.method, r.params).ok();
    }
    if (b.open_requested && !lost) {
      b.open_requested = false;
      if (auto u = link->call("system.web_url", Json::object()); u && u->contains("result"))
        b.open_uri((*u)["result"].value("url", ""));
    }
    bool dirty = false;
    for (int n = 0; n < 16 && !lost; ++n) {
      auto msg = link->next(n == 0 ? 30ms : 0ms);
      if (!msg) {
        lost = true;
        break;
      }
      if (msg->empty()) break;
      const std::string method = msg->value("method", "");
      if (method == "telemetry") dirty = model.update(msg->value("params", Json::object())) || dirty;
      if (method == "event" && (*msg)["params"].value("type", "") == "scene" &&
          (*msg)["params"].contains("saved")) {
        if (auto s = link->call("scene.list", Json::object()); s && s->contains("result")) {
          std::vector<std::string> names;
          for (const auto& x : (*s)["result"].value("scenes", Json::array()))
            names.push_back(x.value("name", ""));
          model.set_scenes(std::move(names));
        }
      }
    }
    if (lost) {
      link.reset();
      model.set_connected(false);
      dirty = true;
      next_try = std::chrono::steady_clock::now() + kRetry;
    }
    if (dirty) b.changed();
  }
  return 0;
}
