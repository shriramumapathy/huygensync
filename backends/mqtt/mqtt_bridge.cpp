#include "mqtt_bridge.hpp"

#include <algorithm>
#include <cerrno>
#include <exception>

#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>
#include <sys/eventfd.h>
#include <sys/socket.h>
#include <unistd.h>

#include "mqtt_codec.hpp"

namespace huysync::backends::mqtt {
namespace {

using api::Json;
constexpr api::ClientId kClient = 1;

// A TCP connection to the broker, or nothing (the reason in `error`).
posix::UniqueFd dial(const std::string& host, std::uint16_t port, std::string& error) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* res = nullptr;
  const std::string service = std::to_string(port);
  if (::getaddrinfo(host.c_str(), service.c_str(), &hints, &res) != 0 || !res) {
    error = "cannot find the broker " + host;
    return {};
  }
  posix::UniqueFd fd;
  for (addrinfo* a = res; a; a = a->ai_next) {
    posix::UniqueFd s(::socket(a->ai_family, a->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, a->ai_protocol));
    if (!s.valid()) continue;
    if (::connect(s.get(), a->ai_addr, a->ai_addrlen) == 0) {
      fd = std::move(s);
      break;
    }
    if (errno != EINPROGRESS) continue;
    pollfd p{s.get(), POLLOUT, 0};
    if (::poll(&p, 1, 3000) == 1) {
      int err = 0;
      socklen_t len = sizeof(err);
      if (::getsockopt(s.get(), SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err == 0) {
        fd = std::move(s);
        break;
      }
    }
  }
  ::freeaddrinfo(res);
  if (!fd.valid()) error = "cannot reach the broker at " + host + ":" + service;
  return fd;
}

}  // namespace

MqttBridge::MqttBridge(BridgeConfig config, util::Clock& clock) : config_(std::move(config)), clock_(clock) {}

MqttBridge::~MqttBridge() { stop(); }

Status MqttBridge::start(api::TransportSink& sink) {
  sink_ = &sink;
  wake_.reset(::eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK));
  if (!wake_.valid()) return Error{ErrorCode::kIo, "eventfd failed"};
  sink_->on_open(kClient);
  thread_ = std::jthread([this](std::stop_token st) { loop(st); });
  return ok_status();
}

void MqttBridge::stop() {
  if (!thread_.joinable()) return;
  thread_.request_stop();
  wake();
  thread_.join();
  if (sink_) sink_->on_close(kClient);
}

void MqttBridge::wake() const noexcept {
  const std::uint64_t one = 1;
  if (wake_.valid()) [[maybe_unused]]
    const auto n = ::write(wake_.get(), &one, sizeof(one));
}

bool MqttBridge::send(api::ClientId client, std::string message) {
  if (client != kClient) return false;
  {
    const std::lock_guard lock(mutex_);
    if (inbox_.size() > 256) inbox_.pop_front();  // a burst of events: the oldest matter least
    inbox_.push_back(std::move(message));
  }
  wake();
  return true;
}

Json MqttBridge::status() const {
  const std::lock_guard lock(mutex_);
  Json j{{"connected", connected_.load()}, {"broker", config_.host + ":" + std::to_string(config_.port)}};
  if (!error_.empty()) j["error"] = error_;
  return j;
}

void MqttBridge::set_error(std::string e) {
  const std::lock_guard lock(mutex_);
  error_ = std::move(e);
}

void MqttBridge::ask(const std::string& method, const Json& params) {
  const int id = next_id_++;
  pending_[id] = method;
  Json req{{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", params}};
  if (snapshot_.zone != "main") req["zone"] = snapshot_.zone;
  sink_->on_message(kClient, api::dump(req));
}

void MqttBridge::on_api(const std::string& message) {
  const Json m = Json::parse(message, nullptr, false);
  if (!m.is_object()) return;
  if (m.contains("id") && m["id"].is_number_integer()) {
    const auto it = pending_.find(m["id"].get<int>());
    if (it == pending_.end()) return;
    const std::string method = it->second;
    pending_.erase(it);
    const Json r = m.value("result", Json());
    if (method == "state.get") state_ = r;
    if (method == "group.list") group_ = r;
    if (method == "scene.list") scenes_ = r;
    if (method == "zone.list") zones_ = r;
    if (method == "state.get" || method == "group.list" || method == "scene.list" || method == "zone.list") {
      snapshot_ = snapshot_from(state_, group_, scenes_, zones_);
      have_snapshot_ = state_.is_object();
    }
    return;
  }
  // An event: what Home Assistant shows may have changed; ask again (at most every few hundred ms).
  if (m.value("method", "") == "event") refresh_ = true;
}

bool MqttBridge::flush_states(std::string& out) {
  if (!have_snapshot_) return false;
  // Discovery again when speakers come or go, so Home Assistant shows the ones there are.
  if (!discovered_ || discovered_speakers_ != snapshot_.speakers.size()) {
    for (const auto& d : discovery(snapshot_, config_.names)) out += publish(d.topic, d.payload, 0, true);
    discovered_ = true;
    discovered_speakers_ = snapshot_.speakers.size();
  }
  for (const auto& s : states(snapshot_, config_.names)) {
    auto& last = published_[s.topic];
    if (last == s.payload) continue;
    last = s.payload;
    out += publish(s.topic, s.payload, 0, s.retain);
  }
  return true;
}

bool MqttBridge::session(const std::stop_token& st) {
  std::string why;
  posix::UniqueFd fd = dial(config_.host, config_.port, why);
  if (!fd.valid()) {
    set_error(why);
    return true;
  }
  ConnectOptions co;
  co.client_id = "huysync-" + config_.names.node;
  co.keepalive_s = config_.keepalive_s;
  co.will = Will{config_.names.base() + "/status", "offline", true};
  co.user = config_.user;
  co.password = config_.password;
  std::string out = connect(co);
  std::string in;
  Decoder decoder;
  bool accepted = false;
  discovered_ = false;
  published_.clear();
  const Duration keepalive = std::chrono::seconds(config_.keepalive_s);
  TimePoint last_sent = clock_.now();
  TimePoint last_heard = clock_.now();
  TimePoint last_refresh{};
  ask("state.get");
  ask("group.list");
  ask("scene.list");
  ask("zone.list");
  while (!st.stop_requested()) {
    // What the server sent meanwhile.
    std::deque<std::string> msgs;
    {
      const std::lock_guard lock(mutex_);
      msgs.swap(inbox_);
    }
    for (const auto& m : msgs) on_api(m);
    const TimePoint now = clock_.now();
    if (refresh_ && now - last_refresh > std::chrono::milliseconds(300)) {
      refresh_ = false;
      last_refresh = now;
      ask("state.get");
      ask("group.list");
      ask("scene.list");
    }
    if (accepted) (void)flush_states(out);
    if (accepted && now - last_sent > keepalive / 2) out += pingreq();
    if (now - last_heard > keepalive + keepalive / 2) {
      set_error("the broker stopped answering");
      break;
    }
    // Send what is waiting.
    while (!out.empty()) {
      const ssize_t n = ::send(fd.get(), out.data(), out.size(), MSG_NOSIGNAL);
      if (n > 0) {
        out.erase(0, static_cast<std::size_t>(n));
        last_sent = now;
      } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
        break;
      } else {
        set_error("the broker closed the connection");
        connected_ = false;
        return true;
      }
    }
    if (out.size() > kMaxPacket * 4) {  // the broker reads nothing: start again rather than pile up
      set_error("the broker is not reading");
      break;
    }
    pollfd p[2] = {{fd.get(), static_cast<short>(POLLIN | (out.empty() ? 0 : POLLOUT)), 0},
                   {wake_.get(), POLLIN, 0}};
    if (::poll(p, 2, 1000) < 0 && errno != EINTR) break;
    if ((p[1].revents & POLLIN) != 0) {
      std::uint64_t v = 0;
      [[maybe_unused]] const auto r = ::read(wake_.get(), &v, sizeof(v));
    }
    if ((p[0].revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
      char buf[4096];
      const ssize_t n = ::recv(fd.get(), buf, sizeof(buf), 0);
      if (n <= 0) {
        set_error("the broker closed the connection");
        break;
      }
      in.append(buf, static_cast<std::size_t>(n));
      last_heard = clock_.now();
      auto packets = decoder.feed(in);
      if (!packets) {
        set_error("the broker sent something that is not MQTT 3.1.1");
        break;
      }
      for (const auto& pk : *packets) {
        if (pk.type == Type::kConnack) {
          if (pk.return_code != 0) {
            set_error(pk.return_code == 4 || pk.return_code == 5
                          ? "the broker refused the user name or password"
                          : "the broker refused the connection");
            connected_ = false;
            return true;
          }
          accepted = true;
          connected_ = true;
          set_error("");
          out += subscribe(packet_id_++, command_filters(config_.names));
        } else if (pk.type == Type::kPublish) {
          if (pk.qos == 1) out += puback(pk.id);
          if (const auto c = command(pk.topic, pk.payload, snapshot_, config_.names)) {
            if (c->request) ask((*c->request)["method"].get<std::string>(), (*c->request)["params"]);
            if (c->zone) {
              snapshot_.zone = *c->zone;
              published_.clear();
              discovered_ = false;
            }
            refresh_ = true;
          }
        }
      }
    }
  }
  connected_ = false;
  if (st.stop_requested()) {
    // Leaving on purpose: say so, then the broker need not use the will.
    std::string bye = publish(config_.names.base() + "/status", "offline", 0, true) + disconnect();
    [[maybe_unused]] const auto n = ::send(fd.get(), bye.data(), bye.size(), MSG_NOSIGNAL);
    return false;
  }
  return true;
}

void MqttBridge::loop(const std::stop_token& st) {
  Duration backoff = std::chrono::seconds(1);
  while (!st.stop_requested()) {
    const TimePoint began = clock_.now();
    bool again = true;
    try {
      again = session(st);
    } catch (const std::exception& e) {  // never lets the daemon go down with the bridge
      connected_ = false;
      set_error(std::string("the bridge stopped on an error: ") + e.what());
    }
    if (!again) return;
    if (clock_.now() - began > std::chrono::seconds(60)) backoff = std::chrono::seconds(1);  // it had worked
    // Wait before trying again, waking early to stop.
    const TimePoint until = clock_.now() + backoff;
    while (!st.stop_requested() && clock_.now() < until) {
      pollfd p{wake_.get(), POLLIN, 0};
      (void)::poll(&p, 1, 200);
      if ((p.revents & POLLIN) != 0) {
        std::uint64_t v = 0;
        [[maybe_unused]] const auto r = ::read(wake_.get(), &v, sizeof(v));
      }
    }
    backoff = std::min<Duration>(backoff * 2, std::chrono::seconds(30));
  }
}

}  // namespace huysync::backends::mqtt
