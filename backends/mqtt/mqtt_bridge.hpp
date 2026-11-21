// MqttBridge (P27): HuygenSync in Home Assistant through an MQTT broker the owner runs. To the API server
// it is a transport with one client, restricted like a paired phone (it cannot stop the daemon, change
// the configuration or take the outputs). On its own thread it keeps a connection to the broker: it
// publishes the discovery messages and the entities' states (only what changed), and turns commands
// into API requests. When the connection drops it tries again, from 1 s up to 30 s apart; the broker
// says "offline" for it through the will. Plain TCP on the LAN; TLS is not offered yet.
// Thread-safety: start/stop from one thread; send/close from the server's threads; status() from any.
// Not real-time code.
#pragma once

#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>

#include "huysync/api/transport.hpp"
#include "huysync/util/clock.hpp"

#include "home_assistant.hpp"
#include "posix/unique_fd.hpp"

namespace huysync::backends::mqtt {

struct BridgeConfig {
  std::string host;
  std::uint16_t port = 1883;
  std::string user;
  std::string password;  // never logged
  HaNames names;
  std::uint16_t keepalive_s = 30;
};

class MqttBridge final : public api::Transport {
 public:
  MqttBridge(BridgeConfig config, util::Clock& clock);
  ~MqttBridge() override;

  Status start(api::TransportSink& sink) override;
  void stop() override;
  bool send(api::ClientId client, std::string message) override;
  void close(api::ClientId client) override { (void)client; }
  [[nodiscard]] bool restricted(api::ClientId) const override { return true; }

  // {connected, broker, error}
  [[nodiscard]] api::Json status() const;

 private:
  void loop(const std::stop_token& st);
  bool session(const std::stop_token& st);  // one connection, until it drops; false: stopping
  void wake() const noexcept;
  void ask(const std::string& method, const api::Json& params = api::Json::object());
  void on_api(const std::string& message);
  bool flush_states(std::string& out);
  void set_error(std::string e);

  BridgeConfig config_;
  util::Clock& clock_;
  api::TransportSink* sink_ = nullptr;
  backends::posix::UniqueFd wake_;
  std::jthread thread_;
  // From the server's threads to the bridge's.
  mutable std::mutex mutex_;
  std::deque<std::string> inbox_;
  std::string error_;
  std::atomic<bool> connected_{false};
  // Bridge thread only.
  int next_id_ = 1;
  std::map<int, std::string> pending_;  // request id -> method
  api::Json state_, group_, scenes_, zones_;
  HaSnapshot snapshot_;
  bool have_snapshot_ = false;
  bool discovered_ = false;
  std::size_t discovered_speakers_ = 0;
  std::map<std::string, std::string> published_;  // topic -> payload, to send only what changed
  std::uint16_t packet_id_ = 1;
  bool refresh_ = false;
};

}  // namespace huysync::backends::mqtt
