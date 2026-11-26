#include "mqtt_bridge.hpp"

#include <algorithm>
#include <array>
#include <exception>

#include "mqtt_codec.hpp"

namespace huysync::backends::mqtt {
namespace {

using api::Json;
constexpr api::ClientId kClient = 1;

// A TCP connection to the broker, or nothing (the reason in `error`).
net::Socket dial(const std::string& host, std::uint16_t port, std::string& error) {
  auto s = net::connect_tcp(host, port, 3000);
  if (s) return std::move(*s);
  error = s.error().code == ErrorCode::kNotFound
              ? "cannot find the broker " + host
              : "cannot reach the broker at " + host + ":" + std::to_string(port);
  return {};
}

}  // namespace

MqttBridge::MqttBridge(BridgeConfig config, util::Clock& clock) : config_(std::move(config)), clock_(clock) {}

MqttBridge::~MqttBridge() { stop(); }

Status MqttBridge::start(api::TransportSink& sink) {
  sink_ = &sink;
  if (!wake_.valid()) return Error{ErrorCode::kIo, "cannot make a wake-up for the MQTT bridge"};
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

void MqttBridge::wake() const noexcept { wake_.notify(); }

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
  net::Socket fd = dial(config_.host, config_.port, why);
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
      const auto w = net::send_some(fd, out);
      if (w.state == net::Io::kOk) {
        out.erase(0, w.n);
        last_sent = now;
      } else if (w.state == net::Io::kWouldBlock) {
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
    std::array<net::PollEntry, 2> p{{{fd.get(), true, !out.empty()}, {wake_.handle(), true, false}}};
    if (net::poll(p, 1000) < 0) break;
    if (p[1].readable) wake_.drain();
    if (p[0].readable || p[0].failed) {
      char buf[4096];
      const auto r = net::recv_some(fd, buf);
      if (r.state == net::Io::kWouldBlock) continue;
      if (r.state != net::Io::kOk) {
        set_error("the broker closed the connection");
        break;
      }
      in.append(buf, r.n);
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
    (void)net::send_some(fd, bye);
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
      std::array<net::PollEntry, 1> p{{{wake_.handle(), true, false}}};
      if (net::poll(p, 200) > 0 && p[0].readable) wake_.drain();
    }
    backoff = std::min<Duration>(backoff * 2, std::chrono::seconds(30));
  }
}

}  // namespace huysync::backends::mqtt
